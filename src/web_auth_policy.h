/**
 * @file src/web_auth_policy.h
 * @brief On-disk administrator password formats, independent of the crypto provider.
 */
#pragma once

#include <array>
#include <charconv>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace http::web_auth {
  inline constexpr int pbkdf2_iterations = 600'000;
  inline constexpr std::string_view prefix = "pbkdf2_sha256$";
  using derived_key_t = std::array<unsigned char, 32>;
  inline constexpr std::size_t digest_length = derived_key_t {}.size() * 2;

  inline std::string lowercase_hex(std::span<const unsigned char> bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 2);
    for (const auto byte : bytes) {
      result.push_back(digits[byte >> 4]);
      result.push_back(digits[byte & 0x0f]);
    }
    return result;
  }

  inline std::string format_password_hash(const derived_key_t &key) {
    return std::string(prefix) + std::to_string(pbkdf2_iterations) + '$' + lowercase_hex(key);
  }

  struct password_hash_t {
    int iterations;  // Zero identifies the original unprefixed SHA-256 format.
    std::string_view digest;
  };

  inline std::optional<password_hash_t> parse_password_hash(std::string_view stored) {
    if (!stored.starts_with(prefix)) {
      // Legacy util::hex encodes the SHA-256 bytes in reverse order and uppercase.
      if (stored.size() != digest_length || stored.find_first_not_of("0123456789ABCDEF") != std::string_view::npos) {
        return std::nullopt;
      }
      return password_hash_t {0, stored};
    }

    stored.remove_prefix(prefix.size());
    const auto separator = stored.find('$');
    if (separator == std::string_view::npos || separator == 0 || stored.front() == '0') {
      return std::nullopt;
    }
    int iterations {};
    const auto end = stored.data() + separator;
    const auto parsed = std::from_chars(stored.data(), end, iterations);
    // Bound work even if a damaged state file contains an enormous cost.
    if (parsed.ec != std::errc {} || parsed.ptr != end || iterations < pbkdf2_iterations || iterations > 2'000'000) {
      return std::nullopt;
    }
    const auto digest = stored.substr(separator + 1);
    if (digest.size() != digest_length || digest.find_first_not_of("0123456789abcdef") != std::string_view::npos) {
      return std::nullopt;
    }
    return password_hash_t {iterations, digest};
  }

  // Only the public format determines the length. Production supplies CRYPTO_memcmp.
  template<class Compare>
  bool constant_time_equal(std::string_view actual, std::string_view expected, Compare compare) {
    return actual.size() == digest_length && expected.size() == digest_length &&
           compare(actual.data(), expected.data(), digest_length) == 0;
  }
}  // namespace http::web_auth
