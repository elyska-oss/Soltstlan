/**
 * @file tests/security/web_auth_config.cc
 * @brief Standalone tests for the Web UI security policies.
 */
#include "src/web_auth_policy.h"

#include <cassert>
#include <string>
#include <string_view>

namespace {
  using namespace std::literals;

  void password_formats() {
    using namespace http::web_auth;
    derived_key_t key {};
    key.front() = 0x0a;
    key.back() = 0xff;
    const auto digest = "0a"s + std::string(60, '0') + "ff";
    const auto stored = format_password_hash(key);
    assert(stored == "pbkdf2_sha256$600000$" + digest);
    const auto parsed = parse_password_hash(stored);
    assert(parsed && parsed->iterations == 600'000 && parsed->digest == digest);
    const auto legacy = std::string(64, 'B');
    const auto old = parse_password_hash(legacy);
    assert(old && old->iterations == 0 && old->digest == legacy);

    for (const auto count : {"", "0", "1", "599999", "-600000", "+600000", "0600000", "600000x", "600000 ", "2000001", "9999999999999"}) {
      assert(!parse_password_hash("pbkdf2_sha256$"s + count + '$' + digest));
    }
    assert(!parse_password_hash(""));
    assert(!parse_password_hash(std::string(64, 'G')));
    assert(!parse_password_hash("other$600000$" + digest));
    assert(!parse_password_hash("pbkdf2_sha256$600000"));
    assert(!parse_password_hash("pbkdf2_sha256$600000$" + legacy));
    assert(!parse_password_hash(stored.substr(0, stored.size() - 1)));
    assert(!parse_password_hash(stored + '$'));
    assert(!parse_password_hash(stored + '\0'));

    std::size_t visited = 0;
    const auto compare = [&](const char *a, const char *b, std::size_t size) {
      unsigned difference = 0;
      for (std::size_t i = 0; i < size; ++i) {
        difference |= a[i] ^ b[i];
        ++visited;
      }
      return difference;
    };
    assert(constant_time_equal(digest, digest, compare));
    assert(!constant_time_equal(legacy, digest, compare));
    assert(!constant_time_equal(digest, digest.substr(0, 63) + '0', compare));
    assert(!constant_time_equal(digest, "", compare));
    assert(!constant_time_equal("", "", compare));
    assert(visited == 3 * digest_length);
  }
}  // namespace

int main() {
  password_formats();
}
