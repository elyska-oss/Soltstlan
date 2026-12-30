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
}  // namespace
