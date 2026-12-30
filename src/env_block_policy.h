/**
 * @file src/env_block_policy.h
 * @brief Validation and serialization of process environment variables.
 */
#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <string>
#include <string_view>

namespace env_block_policy {
  template<class Char>
  [[nodiscard]] constexpr bool valid_env_name(std::basic_string_view<Char> name) noexcept {
    return !name.empty() && !name.contains(static_cast<Char>('=')) && !name.contains(Char {});
  }

  // Boost.Process stores Windows entries separated by NULs. Clean untrusted
  // values before insertion, while we still know where each value ends.
  [[nodiscard]] inline std::string sanitize_env_value(std::string_view value, std::size_t max_len = std::string_view::npos) {
    std::string result;
    result.reserve((std::min)(value.size(), max_len));
    for (const unsigned char ch : value) {
      if (ch < 0x20 || ch == 0x7f) {
        continue;
      }

      // A UTF-8 lead byte encodes the sequence length in its leading ones.
      // Stop before the lead byte if the complete character won't fit.
      const std::size_t width = (std::max)(1, std::countl_one(ch));
      if (width > max_len - result.size()) {
        break;
      }
      result.push_back(static_cast<char>(ch));
    }
    return result;
  }

  // Preserve the caller's order and reject an entire malformed entry so a
  // value can never introduce a second variable or terminate the block early.
  template<class Entries>
  [[nodiscard]] std::wstring build_windows_environment_block(const Entries &entries) {
    std::wstring block;
    for (const auto &[key, data] : entries) {
      const std::wstring_view name {key};
      const std::wstring_view value {data};
      if (!valid_env_name(name) || value.contains(L'\0')) {
        continue;
      }
      block.append(name);
      block.push_back(L'=');
      block.append(value);
      block.push_back(L'\0');
    }
    if (block.empty()) {
      block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
  }
}  // namespace env_block_policy
