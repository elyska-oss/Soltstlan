/**
 * @file tests/unit/test_dpi_scale.cpp
 * @brief Unit and lifecycle feature tests for Windows DPI scaling policy, persistence and display_device integration.
 */
#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <src/platform/windows/dpi_scale_policy.h>

#ifdef _WIN32
  #include <display_device/settings_manager_interface.h>
  #include <display_device/settings_persistence_interface.h>
  #include <nlohmann/json.hpp>
  #include <src/config.h>
  #include <src/display_device.h>
  #include <src/platform/windows/dpi_scale.h>
  #include <src/rtsp.h>
#endif

namespace {
  using namespace platf::dpi_scale;

  TEST(DpiScalePolicy, ValidatesStandardWindowsScaleStepsAndSanitizesOverrides) {
    for (const int step : STANDARD_DPI_SCALES) {
      EXPECT_TRUE(is_valid_dpi_scale(step)) << step;
      EXPECT_EQ(sanitize_global_dpi_scale(step), step);
      EXPECT_EQ(sanitize_client_dpi_scale(step), step);
    }

    for (const int invalid : {-2, -1, 0, 50, 99, 110, 133, 275, 501, 600}) {
      EXPECT_FALSE(is_valid_dpi_scale(invalid)) << invalid;
    }

    EXPECT_EQ(sanitize_global_dpi_scale(-1), DPI_SCALE_DISABLED);
    EXPECT_EQ(sanitize_global_dpi_scale(0), DPI_SCALE_DISABLED);
    EXPECT_EQ(sanitize_global_dpi_scale(137), DPI_SCALE_DISABLED);

    EXPECT_EQ(sanitize_client_dpi_scale(-1), CLIENT_DPI_FOLLOW_GLOBAL);
    EXPECT_EQ(sanitize_client_dpi_scale(0), DPI_SCALE_DISABLED);
    EXPECT_EQ(sanitize_client_dpi_scale(137), CLIENT_DPI_FOLLOW_GLOBAL);
  }

  TEST(DpiScalePolicy, ResolvesPerClientOverrideIndependentlyOfGlobalSetting) {
    // Follow global when client is -1.
    EXPECT_EQ(effective_dpi_scale(200, CLIENT_DPI_FOLLOW_GLOBAL), 200);
    EXPECT_EQ(effective_dpi_scale(0, CLIENT_DPI_FOLLOW_GLOBAL), 0);

    // Explicit client disable (0) suppresses non-zero global setting.
    EXPECT_EQ(effective_dpi_scale(200, DPI_SCALE_DISABLED), 0);

    // Explicit client override (e.g. iPad 300%) overrides both disabled and configured globals.
    EXPECT_EQ(effective_dpi_scale(0, 300), 300);
    EXPECT_EQ(effective_dpi_scale(150, 300), 300);

    // Invalid inputs fall back safely.
    EXPECT_EQ(effective_dpi_scale(137, CLIENT_DPI_FOLLOW_GLOBAL), 0);
    EXPECT_EQ(effective_dpi_scale(150, 137), 150);
  }

  TEST(DpiScalePolicy, ComputesRelativeStepsAndClampsToDriverReportedBounds) {
    // Recommended 150% (index 2 => min_rel = -2), current 150% (cur_rel = 0), max 250% (index 6 => max_rel = 4).
    const dpi_scale_range_t display_4k {.min_rel = -2, .cur_rel = 0, .max_rel = 4};

    const auto to_200 = compute_dpi_scale_plan(display_4k, 200);
    ASSERT_TRUE(to_200.has_value());
    EXPECT_EQ(to_200->current_percent, 150);
    EXPECT_EQ(to_200->applied_percent, 200);
    EXPECT_EQ(to_200->target_rel, 2);
    EXPECT_FALSE(to_200->clamped);

    // Requesting 300% on a display capped at 250% clamps cleanly to max_rel = 4 (250%).
    const auto to_300 = compute_dpi_scale_plan(display_4k, 300);
    ASSERT_TRUE(to_300.has_value());
    EXPECT_EQ(to_300->current_percent, 150);
    EXPECT_EQ(to_300->applied_percent, 250);
    EXPECT_EQ(to_300->target_rel, 4);
    EXPECT_TRUE(to_300->clamped);

    // Restoring back to 100% reaches min_rel = -2 cleanly without clamping.
    const dpi_scale_range_t currently_200 {.min_rel = -2, .cur_rel = 2, .max_rel = 4};
    const auto to_100 = compute_dpi_scale_plan(currently_200, 100);
    ASSERT_TRUE(to_100.has_value());
    EXPECT_EQ(to_100->current_percent, 200);
    EXPECT_EQ(to_100->applied_percent, 100);
    EXPECT_EQ(to_100->target_rel, -2);
    EXPECT_FALSE(to_100->clamped);

    // Recommended 100% (min_rel = 0) up to 350% (max_rel = 8).
    const dpi_scale_range_t display_5k {.min_rel = 0, .cur_rel = 4, .max_rel = 8};
    const auto ipad_300 = compute_dpi_scale_plan(display_5k, 300);
    ASSERT_TRUE(ipad_300.has_value());
    EXPECT_EQ(ipad_300->current_percent, 200);
    EXPECT_EQ(ipad_300->applied_percent, 300);
    EXPECT_EQ(ipad_300->target_rel, 7);
    EXPECT_FALSE(ipad_300->clamped);
  }

  TEST(DpiScalePolicy, RejectsMalformedDriverRangesAndInvalidRequests) {
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = 1, .cur_rel = 1, .max_rel = 3}, 150).has_value());
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = -2, .cur_rel = 0, .max_rel = -3}, 150).has_value());
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = -2, .cur_rel = 5, .max_rel = 4}, 150).has_value());
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = -20, .cur_rel = 0, .max_rel = 2}, 150).has_value());
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = -2, .cur_rel = 0, .max_rel = 4}, 137).has_value());
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = -2, .cur_rel = 0, .max_rel = 4}, 0).has_value());
  }

#ifdef _WIN32
  class fake_dpi_environment_t {
  public:
    struct display_state_t {
      platf::dpi_scale::testing::mock_display_t info;
      dpi_scale_range_t range;
      bool active {true};
    };

    fake_dpi_environment_t() {
      const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
      temp_dir = std::filesystem::temp_directory_path() / ("soltstlan-dpi-test-" + std::to_string(stamp));
      std::filesystem::create_directories(temp_dir);
      state_file = temp_dir / "dpi_scale.state";

      displays["{display-5k}"] = {
        .info = {.device_id = "{display-5k}", .gdi_name = R"(\\.\DISPLAY1)", .primary = true},
        .range = {.min_rel = 0, .cur_rel = 4, .max_rel = 8},  // 100% rec, 200% cur, 350% max
        .active = true,
      };
      displays["{dummy-4k}"] = {
        .info = {.device_id = "{dummy-4k}", .gdi_name = R"(\\.\DISPLAY2)", .primary = false},
        .range = {.min_rel = -2, .cur_rel = 0, .max_rel = 4},  // 150% rec, 150% cur, 250% max
        .active = true,
      };
      displays["{vdisplay}"] = {
        .info = {.device_id = "{vdisplay}", .gdi_name = R"(\\.\DISPLAY3)", .primary = false},
        .range = {.min_rel = 0, .cur_rel = 0, .max_rel = 8},  // 100% rec, 100% cur, 350% max
        .active = true,
      };

      install_backend();
      init(state_file);
    }

    ~fake_dpi_environment_t() {
      display_device::test_reset_display_device();
      platf::dpi_scale::testing::reset_state();
      platf::dpi_scale::testing::set_backend({});
      std::error_code ec;
      std::filesystem::remove_all(temp_dir, ec);
    }

    void install_backend() {
      platf::dpi_scale::testing::set_backend({
        .enumerate = [this]() {
          std::lock_guard lock {mutex};
          std::vector<platf::dpi_scale::testing::mock_display_t> out;
          for (const auto &[id, item] : displays) {
            if (item.active) {
              out.push_back(item.info);
            }
          }
          return out;
        },
        .get_range = [this](const std::string &device_id) -> std::optional<dpi_scale_range_t> {
          std::lock_guard lock {mutex};
          if (const auto it = displays.find(device_id); it != displays.end() && it->second.active) {
            return it->second.range;
          }
          return std::nullopt;
        },
        .set_rel = [this](const std::string &device_id, std::int32_t scale_rel) {
          std::lock_guard lock {mutex};
          const auto it = displays.find(device_id);
          if (it == displays.end() || !it->second.active) {
            return false;
          }
          if (scale_rel < it->second.range.min_rel || scale_rel > it->second.range.max_rel) {
            return false;
          }
          it->second.range.cur_rel = scale_rel;
          return true;
        },
      });
    }

    int current_percent(const std::string &device_id) {
      std::lock_guard lock {mutex};
      const auto &r = displays.at(device_id).range;
      return STANDARD_DPI_SCALES.at(static_cast<std::size_t>(r.cur_rel - r.min_rel));
    }

    void set_active(const std::string &device_id, bool active) {
      std::lock_guard lock {mutex};
      displays.at(device_id).active = active;
    }

    std::mutex mutex;
    std::filesystem::path temp_dir;
    std::filesystem::path state_file;
    std::map<std::string, display_state_t> displays;
  };

  class stub_settings_manager_t final: public display_device::SettingsManagerInterface {
  public:
    explicit stub_settings_manager_t(std::shared_ptr<display_device::SettingsPersistenceInterface> persistence):
        persistence {std::move(persistence)} {}

    [[nodiscard]] display_device::EnumeratedDeviceList enumAvailableDevices() const override {
      return {
        {.m_device_id = "{display-5k}", .m_display_name = R"(\\.\DISPLAY1)", .m_friendly_name = "Primary 5K"},
        {.m_device_id = "{dummy-4k}", .m_display_name = R"(\\.\DISPLAY2)", .m_friendly_name = "Dummy 4K"},
      };
    }

    [[nodiscard]] std::string getDisplayName(const std::string &device_id) const override {
      return device_id;
    }

    [[nodiscard]] ApplyResult applySettings(const display_device::SingleDisplayConfiguration &) override {
      return ApplyResult::Ok;
    }

    [[nodiscard]] RevertResult revertSettings() override {
      std::ignore = persistence->clear();
      return RevertResult::Ok;
    }

    [[nodiscard]] bool resetPersistence() override {
      return persistence->clear();
    }

  private:
    std::shared_ptr<display_device::SettingsPersistenceInterface> persistence;
  };

  TEST(DpiScaleFeature, AppliesClampsPersistsAndRestoresAcrossMultipleClientsAndUnplug) {
    fake_dpi_environment_t env;

    // Client 1 switches 4K dummy plug by GDI name from 150% -> 200%.
    ASSERT_TRUE(apply(R"(\\.\DISPLAY2)", 200, true));
    EXPECT_EQ(env.current_percent("{dummy-4k}"), 200);
    ASSERT_TRUE(std::filesystem::exists(env.state_file));
    const auto saved_doc = nlohmann::json::parse(std::ifstream(env.state_file));
    EXPECT_EQ(saved_doc.at("device_id"), "{dummy-4k}");
    EXPECT_EQ(saved_doc.at("original_percent"), 150);

    // Client 2 (e.g. iPad) requests 300%, which clamps to 250% while preserving original 150%.
    ASSERT_TRUE(apply("{dummy-4k}", 300, true));
    EXPECT_EQ(env.current_percent("{dummy-4k}"), 250);
    const auto still_saved = nlohmann::json::parse(std::ifstream(env.state_file));
    EXPECT_EQ(still_saved.at("original_percent"), 150);

    // If the plug is temporarily inactive when revert runs, state file stays on disk.
    env.set_active("{dummy-4k}", false);
    EXPECT_FALSE(revert());
    EXPECT_TRUE(std::filesystem::exists(env.state_file));

    // Once active again, revert restores 150% and removes dpi_scale.state.
    env.set_active("{dummy-4k}", true);
    ASSERT_TRUE(revert());
    EXPECT_EQ(env.current_percent("{dummy-4k}"), 150);
    EXPECT_FALSE(std::filesystem::exists(env.state_file));
  }

  TEST(DpiScaleFeature, RecoversStaleStateAfterSimulatedHostCrash) {
    fake_dpi_environment_t env;

    // Empty target selects primary 5K monitor (200% -> 300%).
    ASSERT_TRUE(apply("", 300, true));
    EXPECT_EQ(env.current_percent("{display-5k}"), 300);
    ASSERT_TRUE(std::filesystem::exists(env.state_file));

    // Simulate abrupt host crash: drop in-memory state while leaving dpi_scale.state on disk.
    platf::dpi_scale::testing::reset_state();
    EXPECT_EQ(env.current_percent("{display-5k}"), 300);

    // Next startup init() recovers the saved DPI automatically and removes the recovery file.
    init(env.state_file);
    EXPECT_EQ(env.current_percent("{display-5k}"), 200);
    EXPECT_FALSE(std::filesystem::exists(env.state_file));
  }

  TEST(DpiScaleFeature, VirtualDisplaySkipsPersistenceAndDisplaySwitchRevertsPrevious) {
    fake_dpi_environment_t env;

    // Ephemeral virtual display applies 300% without creating dpi_scale.state.
    ASSERT_TRUE(apply(R"(\\.\DISPLAY3)", 300, false));
    EXPECT_EQ(env.current_percent("{vdisplay}"), 300);
    EXPECT_FALSE(std::filesystem::exists(env.state_file));

    // Switching persistent DPI from display A to display B restores display A first.
    ASSERT_TRUE(apply("{dummy-4k}", 200, true));
    EXPECT_EQ(env.current_percent("{dummy-4k}"), 200);
    ASSERT_TRUE(apply("{display-5k}", 300, true));
    EXPECT_EQ(env.current_percent("{dummy-4k}"), 150);
    EXPECT_EQ(env.current_percent("{display-5k}"), 300);

    ASSERT_TRUE(revert());
    EXPECT_EQ(env.current_percent("{display-5k}"), 200);
    EXPECT_FALSE(std::filesystem::exists(env.state_file));
  }

  TEST(DpiScaleFeature, DisplayDeviceConfigureAndRevertDrivesDpiInStandaloneAndManagedModes) {
    fake_dpi_environment_t env;
    using namespace std::chrono_literals;
    display_device::test_set_retry_interval(20ms);
    const auto persistence = display_device::test_make_watched_persistence();
    display_device::test_install_settings_manager(std::make_unique<stub_settings_manager_t>(persistence), persistence);

    config::video_t video = config::video;
    video.output_name = "{display-5k}";
    video.dd.configuration_option = config::video_t::dd_t::config_option_e::disabled;
    video.dd.dpi_scale = 300;
    video.dd.config_revert_delay = 0ms;

    rtsp_stream::launch_session_t session {};
    session.width = 2560;
    session.height = 1440;
    session.fps = 60000;
    session.dpi_scale = CLIENT_DPI_FOLLOW_GLOBAL;

    // Standalone mode (dd_configuration_option == disabled) still applies and reverts DPI.
    display_device::configure_display(video, session);
    EXPECT_EQ(env.current_percent("{display-5k}"), 300);
    display_device::revert_configuration();
    EXPECT_EQ(env.current_percent("{display-5k}"), 200);

    // Managed display_device mode applies per-client DPI override (250%) over global (300%).
    video.dd.configuration_option = config::video_t::dd_t::config_option_e::ensure_active;
    video.dd.resolution_option = config::video_t::dd_t::resolution_option_e::disabled;
    video.dd.refresh_rate_option = config::video_t::dd_t::refresh_rate_option_e::disabled;
    video.dd.hdr_option = config::video_t::dd_t::hdr_option_e::disabled;
    session.dpi_scale = 250;
    display_device::configure_display(video, session);
    EXPECT_EQ(env.current_percent("{display-5k}"), 250);

    // Another client explicitly disables DPI (0), immediately restoring original 200%.
    session.dpi_scale = DPI_SCALE_DISABLED;
    display_device::configure_display(video, session);
    EXPECT_EQ(env.current_percent("{display-5k}"), 200);
  }
#endif
}  // namespace
