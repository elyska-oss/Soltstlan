/**
 * @file src/platform/windows/dpi_scale.cpp
 * @brief Windows per-monitor DPI scaling using CCD DisplayConfig APIs in the console user's context.
 */
#include "dpi_scale.h"

// standard includes
#include <cstdint>
#include <fstream>
#include <mutex>
#include <optional>
#include <vector>

// platform includes
#ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

// lib includes
#include <display_device/windows/win_api_layer.h>
#include <nlohmann/json.hpp>

// local includes
#include "misc.h"
#include "src/logging.h"

using namespace std::literals;

namespace platf::dpi_scale {
  namespace {
    // Stable undocumented Windows CCD types used by Windows Settings for per-monitor DPI scaling.
    constexpr auto DISPLAYCONFIG_DEVICE_INFO_GET_DPI_SCALE_VALUE = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-3);
    constexpr auto DISPLAYCONFIG_DEVICE_INFO_SET_DPI_SCALE_VALUE = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-4);

    struct displayconfig_source_dpi_scale_get_t {
      DISPLAYCONFIG_DEVICE_INFO_HEADER header;
      std::int32_t minScaleRel;
      std::int32_t curScaleRel;
      std::int32_t maxScaleRel;
    };

    struct displayconfig_source_dpi_scale_set_t {
      DISPLAYCONFIG_DEVICE_INFO_HEADER header;
      std::int32_t scaleRel;
    };

    struct saved_dpi_t {
      std::string device_id;
      int original_percent {100};
    };

    struct active_display_t {
      LUID adapter_id {};
      UINT32 source_id {0};
      std::string device_id;
      std::string gdi_name;
      bool primary {false};
    };

    struct state_t {
      std::mutex mutex;
      std::filesystem::path persistence_path;
      std::optional<saved_dpi_t> saved;
#ifdef SUNSHINE_TESTS
      testing::backend_t test_backend {};
#endif
    };

    state_t &state() {
      static state_t instance;
      return instance;
    }

    bool is_safe_state_path(const std::filesystem::path &path) noexcept {
      if (path.empty()) {
        return false;
      }

      const auto check_path = [](const std::filesystem::path &candidate, bool expect_directory) noexcept {
        std::error_code reparse_error;
        if (logging::detail::is_windows_reparse_point(candidate, reparse_error) || reparse_error) {
          return false;
        }
        std::error_code status_error;
        const auto status = std::filesystem::symlink_status(candidate, status_error);
        if (status.type() == std::filesystem::file_type::not_found) {
          return true;
        }
        if (status_error || status.type() == std::filesystem::file_type::symlink) {
          return false;
        }
        return expect_directory ? status.type() == std::filesystem::file_type::directory : status.type() == std::filesystem::file_type::regular;
      };

      if (path.has_parent_path() && !check_path(path.parent_path(), true)) {
        return false;
      }
      return check_path(path, false);
    }

    void remove_state_file_unlocked(const std::filesystem::path &path) noexcept {
      if (path.empty() || !is_safe_state_path(path)) {
        return;
      }
      std::error_code ec;
      std::filesystem::remove(path, ec);
    }

    void write_state_file_unlocked(const std::filesystem::path &path, const saved_dpi_t &entry) {
      if (path.empty() || !is_safe_state_path(path)) {
        return;
      }
      try {
        nlohmann::json doc {
          {"version", 1},
          {"device_id", entry.device_id},
          {"original_percent", entry.original_percent},
        };
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (out) {
          out << doc.dump(2) << '\n';
        }
      } catch (const std::exception &err) {
        BOOST_LOG(warning) << "Failed to persist Windows DPI recovery state: "sv << err.what();
      }
    }

    std::optional<saved_dpi_t> read_state_file_unlocked(const std::filesystem::path &path) {
      if (path.empty() || !is_safe_state_path(path)) {
        return std::nullopt;
      }
      std::error_code ec;
      if (!std::filesystem::exists(path, ec) || ec) {
        return std::nullopt;
      }
      try {
        std::ifstream in(path, std::ios::binary);
        if (!in) {
          return std::nullopt;
        }
        const auto doc = nlohmann::json::parse(in);
        if (!doc.is_object() || doc.value("version", 0) != 1) {
          return std::nullopt;
        }
        const auto device_id = doc.value("device_id", std::string {});
        const int original_percent = doc.value("original_percent", 0);
        if (device_id.empty() || !is_valid_dpi_scale(original_percent)) {
          return std::nullopt;
        }
        return saved_dpi_t {device_id, original_percent};
      } catch (const std::exception &err) {
        BOOST_LOG(warning) << "Could not parse Windows DPI recovery state: "sv << err.what();
        return std::nullopt;
      }
    }

    std::vector<active_display_t> enumerate_active_displays() {
#ifdef SUNSHINE_TESTS
      if (const auto &backend = state().test_backend; backend.enumerate) {
        std::vector<active_display_t> mocked;
        for (const auto &d : backend.enumerate()) {
          active_display_t entry;
          entry.device_id = d.device_id;
          entry.gdi_name = d.gdi_name;
          entry.primary = d.primary;
          mocked.push_back(std::move(entry));
        }
        return mocked;
      }
#endif
      std::vector<DISPLAYCONFIG_PATH_INFO> paths;
      std::vector<DISPLAYCONFIG_MODE_INFO> modes;
      LONG status = ERROR_GEN_FAILURE;
      for (int attempt = 0; attempt < 4; ++attempt) {
        UINT32 path_count = 0;
        UINT32 mode_count = 0;
        status = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count);
        if (status != ERROR_SUCCESS || path_count == 0) {
          return {};
        }

        paths.resize(path_count);
        modes.resize(mode_count);
        status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr);
        if (status == ERROR_SUCCESS) {
          paths.resize(path_count);
          modes.resize(mode_count);
          break;
        }
        if (status != ERROR_INSUFFICIENT_BUFFER) {
          return {};
        }
      }
      if (status != ERROR_SUCCESS) {
        return {};
      }

      display_device::WinApiLayer api;
      std::vector<active_display_t> result;
      result.reserve(paths.size());

      for (const auto &path : paths) {
        active_display_t entry;
        entry.adapter_id = path.sourceInfo.adapterId;
        entry.source_id = path.sourceInfo.id;
        entry.device_id = api.getDeviceId(path);

        DISPLAYCONFIG_SOURCE_DEVICE_NAME source_name {};
        source_name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source_name.header.size = sizeof(source_name);
        source_name.header.adapterId = path.sourceInfo.adapterId;
        source_name.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source_name.header) == ERROR_SUCCESS) {
          entry.gdi_name = to_utf8(source_name.viewGdiDeviceName);
        }

        if (path.sourceInfo.modeInfoIdx < modes.size() &&
            modes[path.sourceInfo.modeInfoIdx].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
          const auto &pos = modes[path.sourceInfo.modeInfoIdx].sourceMode.position;
          entry.primary = (pos.x == 0 && pos.y == 0);
        }

        if (!entry.device_id.empty() || !entry.gdi_name.empty()) {
          result.push_back(std::move(entry));
        }
      }

      return result;
    }

    std::optional<active_display_t> select_target_display(const std::vector<active_display_t> &displays, const std::string &target_display_or_id) {
      if (displays.empty()) {
        return std::nullopt;
      }
      if (!target_display_or_id.empty()) {
        for (const auto &display : displays) {
          if (display.device_id == target_display_or_id || display.gdi_name == target_display_or_id) {
            return display;
          }
        }
        return std::nullopt;
      }

      for (const auto &display : displays) {
        if (display.primary) {
          return display;
        }
      }
      return displays.front();
    }

    std::optional<dpi_scale_range_t> query_dpi_range_as_user(const active_display_t &display) {
#ifdef SUNSHINE_TESTS
      if (const auto &backend = state().test_backend; backend.get_range) {
        return backend.get_range(display.device_id);
      }
#endif
      displayconfig_source_dpi_scale_get_t info {};
      info.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_DPI_SCALE_VALUE;
      info.header.size = sizeof(info);
      info.header.adapterId = display.adapter_id;
      info.header.id = display.source_id;

      LONG status = ERROR_GEN_FAILURE;
      const auto ec = platf::run_as_console_user([&]() -> std::error_code {
        status = DisplayConfigGetDeviceInfo(&info.header);
        if (status != ERROR_SUCCESS) {
          return {static_cast<int>(status), std::system_category()};
        }
        return {};
      });
      if (ec || status != ERROR_SUCCESS) {
        BOOST_LOG(debug) << "Unable to query Windows DPI scale for display ["sv << display.device_id << "]: "sv << ec.message();
        return std::nullopt;
      }
      return dpi_scale_range_t {
        .min_rel = info.minScaleRel,
        .cur_rel = info.curScaleRel,
        .max_rel = info.maxScaleRel,
      };
    }

    bool set_dpi_rel_as_user(const active_display_t &display, std::int32_t scale_rel) {
#ifdef SUNSHINE_TESTS
      if (const auto &backend = state().test_backend; backend.set_rel) {
        return backend.set_rel(display.device_id, scale_rel);
      }
#endif
      displayconfig_source_dpi_scale_set_t info {};
      info.header.type = DISPLAYCONFIG_DEVICE_INFO_SET_DPI_SCALE_VALUE;
      info.header.size = sizeof(info);
      info.header.adapterId = display.adapter_id;
      info.header.id = display.source_id;
      info.scaleRel = scale_rel;

      LONG status = ERROR_GEN_FAILURE;
      const auto ec = platf::run_as_console_user([&]() -> std::error_code {
        status = DisplayConfigSetDeviceInfo(&info.header);
        if (status != ERROR_SUCCESS) {
          return {static_cast<int>(status), std::system_category()};
        }
        return {};
      });
      if (ec || status != ERROR_SUCCESS) {
        BOOST_LOG(warning) << "Unable to apply Windows DPI scale for display ["sv << display.device_id << "]: "sv << ec.message();
        return false;
      }
      return true;
    }

    bool revert_unlocked(state_t &st) {
      if (!st.saved) {
        return true;
      }

      const auto displays = enumerate_active_displays();
      const auto target = select_target_display(displays, st.saved->device_id);
      if (!target) {
        BOOST_LOG(debug) << "Saved DPI display ["sv << st.saved->device_id << "] is not active; keeping recovery state."sv;
        return false;
      }

      const auto range = query_dpi_range_as_user(*target);
      if (!range) {
        return false;
      }
      const auto plan = compute_dpi_scale_plan(*range, st.saved->original_percent);
      if (!plan) {
        BOOST_LOG(warning) << "Saved DPI range for display ["sv << st.saved->device_id << "] was invalid; clearing recovery state."sv;
        st.saved.reset();
        remove_state_file_unlocked(st.persistence_path);
        return true;
      }

      if (plan->current_percent != plan->applied_percent) {
        if (!set_dpi_rel_as_user(*target, plan->target_rel)) {
          return false;
        }
        BOOST_LOG(info) << "Restored Windows display DPI on ["sv << target->device_id
                        << "] from "sv << plan->current_percent << "% to "sv << plan->applied_percent << '%' << (plan->clamped ? " (clamped)"sv : ""sv);
      }

      st.saved.reset();
      remove_state_file_unlocked(st.persistence_path);
      return true;
    }
  }  // namespace

  void init(const std::filesystem::path &persistence_filepath) {
    auto &st = state();
    std::lock_guard lock {st.mutex};
    st.persistence_path = persistence_filepath;
    st.saved = read_state_file_unlocked(st.persistence_path);
    if (st.saved) {
      BOOST_LOG(info) << "Found pending Windows DPI recovery for display ["sv << st.saved->device_id
                      << "] ("sv << st.saved->original_percent << "%); attempting restore."sv;
      revert_unlocked(st);
    }
  }

  bool apply(const std::string &target_display_or_id, int requested_percent, bool persist) {
    const int sanitized = sanitize_global_dpi_scale(requested_percent);
    if (sanitized == DPI_SCALE_DISABLED) {
      return true;
    }

    auto &st = state();
    std::lock_guard lock {st.mutex};

    const auto displays = enumerate_active_displays();
    const auto target = select_target_display(displays, target_display_or_id);
    if (!target) {
      BOOST_LOG(warning) << "Could not locate active Windows display ["sv << target_display_or_id << "] for DPI scaling."sv;
      return false;
    }

    // If a different display still has an active DPI override, restore it before switching targets.
    if (st.saved && st.saved->device_id != target->device_id) {
      revert_unlocked(st);
    }

    const auto range = query_dpi_range_as_user(*target);
    if (!range) {
      return false;
    }
    const auto plan = compute_dpi_scale_plan(*range, sanitized);
    if (!plan) {
      BOOST_LOG(warning) << "Windows reported an unsupported DPI scaling range for display ["sv << target->device_id << "]."sv;
      return false;
    }

    if (plan->current_percent == plan->applied_percent) {
      BOOST_LOG(debug) << "Display ["sv << target->device_id << "] is already at "sv << plan->applied_percent << "% DPI."sv;
      return true;
    }

    const bool newly_saved = persist && !st.saved && !target->device_id.empty();
    if (newly_saved) {
      st.saved = saved_dpi_t {target->device_id, plan->current_percent};
      write_state_file_unlocked(st.persistence_path, *st.saved);
    }

    if (!set_dpi_rel_as_user(*target, plan->target_rel)) {
      if (newly_saved) {
        st.saved.reset();
        remove_state_file_unlocked(st.persistence_path);
      }
      return false;
    }

    if (plan->clamped) {
      BOOST_LOG(info) << "Applied Windows display DPI "sv << plan->applied_percent << "% (clamped from requested "sv
                      << sanitized << "%) on ["sv << target->device_id << "] (was "sv << plan->current_percent << "%)."sv;
    } else {
      BOOST_LOG(info) << "Applied Windows display DPI "sv << plan->applied_percent << "% on ["sv << target->device_id
                      << "] (was "sv << plan->current_percent << "%)."sv;
    }
    return true;
  }

  bool revert() {
    auto &st = state();
    std::lock_guard lock {st.mutex};
    return revert_unlocked(st);
  }

  void reset_persistence() {
    auto &st = state();
    std::lock_guard lock {st.mutex};
    st.saved.reset();
    remove_state_file_unlocked(st.persistence_path);
  }

  void shutdown() {
    revert();
  }

#ifdef SUNSHINE_TESTS
  namespace testing {
    void set_backend(backend_t backend) {
      auto &st = state();
      std::lock_guard lock {st.mutex};
      st.test_backend = std::move(backend);
    }

    void reset_state() {
      auto &st = state();
      std::lock_guard lock {st.mutex};
      st.saved.reset();
      st.persistence_path.clear();
    }
  }  // namespace testing
#endif
}  // namespace platf::dpi_scale
