/**
 * @file src/config_security_policy.h
 * @brief Boundaries for writing a line-oriented configuration through the Web UI.
 */
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace config::security {
  inline constexpr std::array<std::string_view, 7> local_only_keys {
    "allow_elevated_commands",
    "log_path",
    "file_apps",
    "credentials_file",
    "file_state",
    "pkey",
    "cert"
  };

  constexpr bool local_only(std::string_view key) {
    return std::ranges::find(local_only_keys, key) != local_only_keys.end();
  }

  // The legacy boolean parser treats any string containing '1' as true.
  // Privilege elevation requires an exact opt-in, including before a comment.
  constexpr bool explicit_opt_in(std::string_view value) {
    value = value.substr(0, value.find_last_not_of(" \t") + 1);
    return value == "enabled" || value == "enable" || value == "true" || value == "on" || value == "yes" || value == "1";
  }

  constexpr bool valid_key(std::string_view key) {
    // Whitespace, comments and '=' can change which key parse_option sees.
    return !key.empty() && key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == std::string_view::npos;
  }

  constexpr bool valid_value(std::string_view value) {
    // Windows text streams also treat Ctrl-Z as end of file.
    if (value.find_first_of("\r\n\0\x1a", 0, 4) != std::string_view::npos) {
      return false;
    }
    const auto start = value.find_first_not_of(" \t");
    if (start == std::string_view::npos || value[start] != '[') {
      return true;
    }
    // The host resumes parsing after the matching ']', even on the same line.
    // An unterminated list could also swallow a following local setting.
    std::size_t depth = 1;
    for (auto i = start + 1; i < value.size(); ++i) {
      if (value[i] == '[') {
        ++depth;
      } else if (value[i] == ']' && --depth == 0) {
        return value.find_first_not_of(" \t", i + 1) == std::string_view::npos;
      }
    }
    return false;
  }

  // The UI replaces all editable overrides. Omission restores their defaults,
  // but a local setting must survive omission or an unchanged GET round trip.
  inline std::optional<std::string> merge_web_config(const std::unordered_map<std::string, std::string> &existing, std::map<std::string, std::string> updates) {
    for (const auto &[key, value] : updates) {
      if (!valid_key(key) || !valid_value(value)) {
        return std::nullopt;
      }
      if (local_only(key)) {
        const auto it = existing.find(key);
        if (it == existing.end() || it->second != value) {
          return std::nullopt;
        }
      }
    }
    for (const auto &[key, value] : existing) {
      if (local_only(key)) {
        if (!valid_value(value)) {
          return std::nullopt;
        }
        updates.try_emplace(key, value);
      }
    }
    std::string result;
    for (const auto &[key, value] : updates) {
      // A client may post the complete GET response, including server metadata.
      if (key == "status" || key == "platform" || key == "version" || key == "vdisplayStatus" || key == "windowsGamepad") {
        continue;
      }
      if (!value.empty() || local_only(key)) {
        result.append(key).append(" = ").append(value).push_back('\n');
      }
    }
    return result;
  }
}  // namespace config::security
