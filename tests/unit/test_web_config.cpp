/**
 * @file tests/unit/test_web_config.cpp
 * @brief Exercise Web UI updates with the host's actual config parser.
 */
#include <gtest/gtest.h>
#include <src/config.h>
#include <src/config_security_policy.h>

namespace {
  TEST(WebConfig, LocalElevationRequiresAnExplicitOptIn) {
    EXPECT_FALSE(config::sunshine.allow_elevated_commands);
    for (const auto *value : {"disabled", "false", "0", "10", "disabled1", "bad1", ""}) {
      EXPECT_FALSE(config::security::explicit_opt_in(value));
    }
    const auto settings = config::parse_config("allow_elevated_commands = enabled # reviewed locally\r\n");
    EXPECT_TRUE(config::security::explicit_opt_in(settings.at("allow_elevated_commands")));
  }

  TEST(WebConfig, LocalPathsAndCommandsSurviveAWebSave) {
    const auto existing = config::parse_config(
      "log_path = D:\\Host logs\\host.log\r\n"
      "file_apps = host apps.json\r\n"
      "credentials_file = credentials/admin.json\r\n"
      "file_state = state.json\r\n"
      "pkey = credentials/key.pem\r\n"
      "cert = credentials/cert.pem\r\n"
      "allow_elevated_commands = enabled\r\n"
      "port = 50000\r\n"
    );
    const auto saved = config::security::merge_web_config(
      existing,
      {{"log_path", existing.at("log_path")},
       {"allow_elevated_commands", existing.at("allow_elevated_commands")},
       {"origin_web_ui_allowed", "lan"},
       {"global_prep_cmd", R"([{"do":"fixture","undo":"cleanup","elevated":false}])"}
      }
    );
    ASSERT_TRUE(saved);
    const auto restored = config::parse_config(*saved);
    for (const auto &[key, value] : existing) {
      if (key != "port") {
        EXPECT_EQ(restored.at(key), value) << key;
      }
    }
    EXPECT_FALSE(restored.contains("port"));
    EXPECT_EQ(restored.at("origin_web_ui_allowed"), "lan");
    EXPECT_EQ(restored.at("global_prep_cmd"), R"([{"do":"fixture","undo":"cleanup","elevated":false}])");
  }

  TEST(WebConfig, RejectsStalePathsAndParserDelimitersBeforeWriting) {
    const auto existing = config::parse_config("log_path = local.log\n");
    EXPECT_FALSE(config::security::merge_web_config(existing, {{"log_path", "old.log"}}));
    EXPECT_FALSE(config::security::merge_web_config(existing, {{" log_path ", "old.log"}}));
    EXPECT_FALSE(config::security::merge_web_config(existing, {{"sunshine_name", "host\r\ncert = other"}}));
    EXPECT_FALSE(config::security::merge_web_config(existing, {{"keybindings", "[] allow_elevated_commands = enabled"}}));
  }

  TEST(WebConfig, CapsStreamResolutionAndAppliesUpstreamNetworkAndCaptureOptions) {
    const auto original_video = config::video;
    const auto original_stream = config::stream;
    const auto original_input = config::input;
    const auto original_audio = config::audio;
    const auto original_nvhttp = config::nvhttp;
    const auto original_sunshine = config::sunshine;

    config::stream.file_apps = SUNSHINE_SOURCE_DIR "/tests/unit/test_web_config.cpp";
    config::video.max_stream_width = 0;
    config::video.max_stream_height = 0;
    config::apply_config_for_test(
      "max_stream_resolution = 2560x1440\n"
      "fec_percentage = 0\n"
      "packetsize = 1346\n"
      "dscp_tagging = disabled\n"
      "fp16_sdr_gamma_encoded = enabled\n"
      "key_rightalt_to_key_win = enabled\n"
    );

    EXPECT_EQ(config::video.max_stream_width, 2560);
    EXPECT_EQ(config::video.max_stream_height, 1440);
    EXPECT_EQ(config::stream.fec_percentage, 0);
    EXPECT_EQ(config::stream.packetsize, 1346);
    EXPECT_FALSE(config::stream.dscp_tagging);
    EXPECT_TRUE(config::video.fp16_sdr_gamma_encoded);
    EXPECT_TRUE(config::input.key_rightalt_to_key_win);

    int width = 5120;
    int height = 2880;
    EXPECT_TRUE(config::cap_stream_resolution(width, height));
    EXPECT_EQ(width, 2560);
    EXPECT_EQ(height, 1440);

    int small_width = 1920;
    int small_height = 1080;
    EXPECT_FALSE(config::cap_stream_resolution(small_width, small_height));
    EXPECT_EQ(small_width, 1920);
    EXPECT_EQ(small_height, 1080);

    config::video.dd.dpi_scale = 0;
    config::input.mouse_sensitivity = 1.0;
    config::apply_config_for_test(
      "dd_dpi_scale = 200\n"
      "mouse_sensitivity = 1.75\n"
    );
    EXPECT_EQ(config::video.dd.dpi_scale, 200);
    EXPECT_DOUBLE_EQ(config::input.mouse_sensitivity, 1.75);

    config::apply_config_for_test(
      "dd_dpi_scale = 137\n"
      "mouse_sensitivity = 25.0\n"
    );
    EXPECT_EQ(config::video.dd.dpi_scale, 0);
    EXPECT_DOUBLE_EQ(config::input.mouse_sensitivity, 1.75);

    config::video = original_video;
    config::stream = original_stream;
    config::input = original_input;
    config::audio = original_audio;
    config::nvhttp = original_nvhttp;
    config::sunshine = original_sunshine;
  }
}  // namespace
