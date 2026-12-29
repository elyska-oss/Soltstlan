/**
 * @file src/web_ui_session.h
 * @brief The single administrator session owned by the Web UI server.
 */
#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

#include "crypto.h"

namespace confighttp {
  class web_session_t {
    using clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds lifetime {std::chrono::days {15}};
    static constexpr std::string_view prefix = "soltstlan_session=";
    static constexpr std::size_t token_size = 64;

    std::optional<crypto::sha256_t> digest;
    clock::time_point expires;

    static std::string cookie(const std::string &token, std::chrono::seconds max_age) {
      return std::string(prefix) + token + "; Path=/; Secure; HttpOnly; SameSite=Strict; Max-Age=" + std::to_string(max_age.count());
    }

  public:
    std::string start(const std::string &salt, clock::time_point now = clock::now()) {
      const auto token = crypto::rand_alphabet(token_size);
      digest = crypto::hash(token + salt);
      expires = now + lifetime;
      return cookie(token, lifetime);
    }

    std::string end() {
      digest.reset();
      return cookie({}, std::chrono::seconds::zero());
    }

    bool accepts(std::string_view cookies, const std::string &salt, clock::time_point now = clock::now()) const {
      if (!digest || now >= expires) {
        return false;
      }

      while (!cookies.empty()) {
        const auto separator = cookies.find(';');
        auto item = cookies.substr(0, separator);
        while (item.starts_with(' ') || item.starts_with('\t')) {
          item.remove_prefix(1);
        }
        if (item.starts_with(prefix)) {
          item.remove_prefix(prefix.size());
          return item.size() == token_size && crypto::hash(std::string(item) + salt) == *digest;
        }
        if (separator == std::string_view::npos) {
          break;
        }
        cookies.remove_prefix(separator + 1);
      }
      return false;
    }
  };
}  // namespace confighttp
