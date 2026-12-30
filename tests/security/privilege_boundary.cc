/**
 * @file tests/security/privilege_boundary.cc
 * @brief Standalone regression tests for Windows command and environment policies.
 */
#include "src/env_block_policy.h"
#include "src/windows_privilege_policy.h"

#include <algorithm>
#include <cassert>
#include <map>
#include <string>
#include <string_view>

namespace {
  using namespace std::literals;
  using env_block_policy::build_windows_environment_block;
  using env_block_policy::sanitize_env_value;
  using windows_privilege_policy::may_request_linked_token;
  using environment_t = std::map<std::wstring, std::wstring>;

  static_assert(!may_request_linked_token(false, false));
  static_assert(!may_request_linked_token(false, true));
  static_assert(!may_request_linked_token(true, false));
  static_assert(may_request_linked_token(true, true));
  static_assert(env_block_policy::valid_env_name("APOLLO_CLIENT_NAME"sv));
  static_assert(!env_block_policy::valid_env_name(""sv));
  static_assert(!env_block_policy::valid_env_name("PATH=extra"sv));
  static_assert(!env_block_policy::valid_env_name("PATH\0extra"sv));

  void test_block_boundaries() {
    assert(build_windows_environment_block(environment_t {}) == L"\0\0"sv);
    const environment_t invalid {
      {L"", L"empty"},
      {L"=C:", L"drive"},
      {L"B=BAD", L"split"},
      {L"C\0INJECT"s, L"value"},
      {L"D", L"\0INJECT=1"s},
      {L"E", L"ok\0\0INJECT=2"s},
      {L"F", L"trailing\0"s}
    };
    assert(build_windows_environment_block(invalid) == L"\0\0"sv);

    auto mixed = invalid;
    mixed[L"A"] = L"";
    mixed[L"Z"] = L"one=two=three";
    assert(build_windows_environment_block(mixed) == L"A=\0Z=one=two=three\0\0"sv);

    // A NUL at any offset must neither create an entry nor hide the next one.
    const std::wstring payload = L"EXTRA=bad";
    for (std::size_t offset = 0; offset <= payload.size(); ++offset) {
      auto value = payload;
      value.insert(offset, 1, L'\0');
      const environment_t entries {{L"A", value}, {L"B", L"kept"}};
      assert(build_windows_environment_block(entries) == L"B=kept\0\0"sv);
    }
  }

  void test_unicode() {
    // Spell out UTF-16 code units so the same test runs on 32-bit wchar_t hosts.
    const std::wstring surrogate_pair {static_cast<wchar_t>(0xd83d), static_cast<wchar_t>(0xde80)};
    const environment_t entries {{L"\u540d\u524d", L"\u00e9\u2603" + surrogate_pair}};
    const auto expected = L"\u540d\u524d=\u00e9\u2603"s + surrogate_pair + L"\0\0"s;
    assert(build_windows_environment_block(entries) == expected);
  }

  void test_large_block() {
    constexpr std::size_t length = 2 * 1024 * 1024;
    environment_t entries;
    entries[L"BIG"].assign(length, L'x');
    const auto block = build_windows_environment_block(entries);
    assert(block.size() == 4 + length + 2);
    assert(block.starts_with(L"BIG="));
    assert(std::count(block.begin(), block.end(), L'x') == length);
    assert(block.ends_with(L"\0\0"sv));
  }

  void test_client_values() {
    assert(sanitize_env_value("", 10).empty());
    assert(sanitize_env_value("abc", 0).empty());
    assert(sanitize_env_value("abc", 3) == "abc");
    assert(sanitize_env_value("a\r\nb\0cd"sv, 3) == "abc");
    assert(sanitize_env_value("a\0b\rc\nd"sv) == "abcd");
    assert(sanitize_env_value("\t\1\2\37\177", 12).empty());
    assert(sanitize_env_value("device\0PATH=bad\r\n\0X=1"sv, 256) == "devicePATH=badX=1");
    assert(sanitize_env_value("642012345", 64) == "642012345");
    assert(sanitize_env_value("Caf\u00e9", 4) == "Caf");
    assert(sanitize_env_value("Caf\u00e9", 5) == "Caf\u00e9");
    assert(sanitize_env_value("a\u2603", 3) == "a");
    assert(sanitize_env_value("\U0001f680", 3).empty());
    assert(sanitize_env_value("\U0001f680!", 4) == "\U0001f680");
    assert(sanitize_env_value("\0a\r\u2603b"sv, 4) == "a\u2603");
    assert(sanitize_env_value(std::string(2 * 1024 * 1024, 'z'), 256) == std::string(256, 'z'));
  }
}  // namespace

int main() {
  test_block_boundaries();
  test_unicode();
  test_large_block();
  test_client_values();
}
