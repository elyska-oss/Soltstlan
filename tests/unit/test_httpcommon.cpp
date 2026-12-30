/**
 * @file tests/unit/test_httpcommon.cpp
 * @brief Test src/httpcommon.*.
 */
// test imports
#include "../tests_common.h"

// standard imports
#include <cstdlib>
#include <filesystem>
#include <fstream>

// lib imports
#include <curl/curl.h>
#include <nlohmann/json.hpp>

// local imports
#include <src/config.h>
#include <src/file_handler.h>
#include <src/httpcommon.h>
#include <src/web_auth_policy.h>

namespace {
  using http::password_match_e;
  using nlohmann::json;

  TEST(WebAuth, VerifiesLegacyAndPbkdf2KnownAnswers) {
    const std::string salt = "sample-salt-1234";
    const std::string legacy = "5F5D894E7940B51168FB9FD5FE93DCA01C301C4E65A2BB888C719A3129E1FA1A";
    const std::string current = "pbkdf2_sha256$600000$0badcd792664042246a67e6a33f27c4d39e9fec6d46b0d792e445fd907f2ae52";
    EXPECT_EQ(http::verify_user_password("test-password", salt, legacy), password_match_e::legacy);
    EXPECT_EQ(http::verify_user_password("test-password", salt, current), password_match_e::current);
    for (const auto &stored : {legacy, current}) {
      EXPECT_EQ(http::verify_user_password("wrong", salt, stored), password_match_e::invalid);
      EXPECT_EQ(http::verify_user_password("test-password", "other", stored), password_match_e::invalid);
      EXPECT_EQ(http::verify_user_password("test-password", salt, stored + '0'), password_match_e::invalid);
    }
    const std::string embedded = "pbkdf2_sha256$600000$ffcd522b2d99d4e454d2e2f073a3439c28d5a4e390bf94d671b57720514e6d65";
    EXPECT_EQ(http::verify_user_password(std::string("test\0password", 13), salt, embedded), password_match_e::current);
    EXPECT_EQ(http::verify_user_password("test", salt, embedded), password_match_e::invalid);
  }

  class WebCredentials: public testing::Test {
  protected:
    static constexpr auto name = "fixture-admin";
    const std::filesystem::path directory = std::filesystem::temp_directory_path() / uuid_util::uuid_t::generate().string();
    const std::string file = (directory / "credentials.json").string();
    const std::string state = (directory / "soltstlan_state.json").string();
    const std::string username = config::sunshine.username;
    const std::string password = config::sunshine.password;
    const std::string salt = config::sunshine.salt;
    bool created = false;

    void SetUp() override {
      created = std::filesystem::create_directory(directory);
      ASSERT_TRUE(created);
    }

    void TearDown() override {
      config::sunshine.username = username;
      config::sunshine.password = password;
      config::sunshine.salt = salt;
      if (created) {
        std::filesystem::remove(file);
        std::filesystem::remove(state);
        std::filesystem::remove(directory);
      }
    }
  };

  TEST_F(WebCredentials, WindowsDefaultsKeepLegacyAdminsWithoutReopeningSetup) {
    const auto selected = [&]() {
      return http::default_windows_credentials_file(file, state);
    };
    EXPECT_EQ(selected(), file);
    std::ofstream(state) << R"({"root":{"named_devices":[]}})";
    EXPECT_EQ(selected(), file);

    std::ofstream(state) << json {
      {"username", name},
      {"salt", "sample-salt-1234"},
      {"password", "5F5D894E7940B51168FB9FD5FE93DCA01C301C4E65A2BB888C719A3129E1FA1A"}
    };
    EXPECT_EQ(selected(), state);
    std::ofstream(file) << "{}";
    EXPECT_EQ(selected(), state);
    ASSERT_EQ(http::reload_user_creds(selected()), 0);
    EXPECT_EQ(http::verify_user_password("test-password", config::sunshine.salt, config::sunshine.password), password_match_e::legacy);

    ASSERT_EQ(http::save_user_creds(file, "new-admin", "other-password"), 0);
    EXPECT_EQ(selected(), file);
    ASSERT_EQ(http::reload_user_creds(selected()), 0);
    EXPECT_EQ(config::sunshine.username, "new-admin");
    std::ofstream(file) << R"({"username":"partial"})";
    EXPECT_EQ(selected(), file);
    EXPECT_NE(http::reload_user_creds(selected()), 0);
  }

  TEST_F(WebCredentials, SavesAndReloadsFreshSaltPreservingPairings) {
    EXPECT_FALSE(http::user_creds_exist(file));
    const json pairing {{"uniqueid", "fixture-host"}, {"named_devices", json::array()}};
    std::ofstream(file) << json {{"root", pairing}};
    EXPECT_FALSE(http::user_creds_exist(file));
    std::string previous_salt;
    for (int attempt = 0; attempt < 2; ++attempt) {
      ASSERT_EQ(http::save_user_creds(file, name, "test-password"), 0);
      EXPECT_TRUE(http::user_creds_exist(file));
      ASSERT_EQ(http::reload_user_creds(file), 0);
      EXPECT_EQ(config::sunshine.username, name);
      EXPECT_NE(config::sunshine.salt, previous_salt);
      previous_salt = config::sunshine.salt;
      const auto hash = http::web_auth::parse_password_hash(config::sunshine.password);
      ASSERT_TRUE(hash);
      EXPECT_EQ(hash->iterations, 600'000);
      EXPECT_EQ(http::verify_user_password("test-password", config::sunshine.salt, config::sunshine.password), password_match_e::current);
      const auto saved = json::parse(std::ifstream(file));
      EXPECT_EQ(saved.at("root"), pairing);
    }
  }

  TEST_F(WebCredentials, InvalidStateCannotReopenSetupOrPartiallyReplaceCredentials) {
    for (const auto *input : {"{", "[]", R"({"username":"other"})", R"({"username":"other","password":"invalid","salt":"fixture"})"}) {
      std::ofstream(file) << input;
      EXPECT_TRUE(http::user_creds_exist(file));
      EXPECT_NE(http::reload_user_creds(file), 0);
      EXPECT_EQ(config::sunshine.username, username);
      EXPECT_EQ(config::sunshine.password, password);
      EXPECT_EQ(config::sunshine.salt, salt);
    }
  }
}  // namespace

struct UrlEscapeTest: testing::TestWithParam<std::tuple<std::string, std::string>> {};

TEST_P(UrlEscapeTest, Run) {
  const auto &[input, expected] = GetParam();
  ASSERT_EQ(http::url_escape(input), expected);
}

INSTANTIATE_TEST_SUITE_P(
  UrlEscapeTests,
  UrlEscapeTest,
  testing::Values(
    std::make_tuple("igdb_0123456789", "igdb_0123456789"),
    std::make_tuple("../../../", "..%2F..%2F..%2F"),
    std::make_tuple("..*\\", "..%2A%5C")
  )
);

struct UrlGetHostTest: testing::TestWithParam<std::tuple<std::string, std::string>> {};

TEST_P(UrlGetHostTest, Run) {
  const auto &[input, expected] = GetParam();
  ASSERT_EQ(http::url_get_host(input), expected);
}

INSTANTIATE_TEST_SUITE_P(
  UrlGetHostTests,
  UrlGetHostTest,
  testing::Values(
    std::make_tuple("https://images.igdb.com/example.txt", "images.igdb.com"),
    std::make_tuple("http://localhost:8080", "localhost"),
    std::make_tuple("https://images.igdb.com.example.org/", "images.igdb.com.example.org"),
    std::make_tuple("https://user@images.igdb.com/", ""),
    std::make_tuple(std::string("https://images.igdb.com/") + '\0' + "ignored", ""),
    std::make_tuple("nonsense!!}{::", "")
  )
);

namespace {
  class DownloadSecurity: public testing::Test {
  protected:
    const std::string destination = (std::filesystem::temp_directory_path() / uuid_util::uuid_t::generate().string()).string();

    void SetUp() override {
      ASSERT_EQ(file_handler::write_file(destination.c_str(), "original"), 0);
    }

    void TearDown() override {
      std::filesystem::remove(destination);
    }
  };

  TEST_F(DownloadSecurity, DisallowsFileUrls) {
    const auto path = std::filesystem::path(destination).generic_string();
    const auto url = (path.starts_with('/') ? "file://" : "file:///") + path;
    EXPECT_FALSE(http::download_file(url, destination));
    EXPECT_EQ(file_handler::read_file(destination.c_str()), "original");
  }

  TEST_F(DownloadSecurity, RejectsErrorsAndOversizeResponsesBeforeReplacingFile) {
    const auto *fixture = std::getenv("SOLTSTLAN_TEST_HTTP");
    if (!fixture) {
      GTEST_SKIP() << "Requires the loopback server in tests/web/run-with-http.js";
    }
    const std::string base = fixture;
    for (const auto *path : {"/missing", "/too-large", "/too-large-chunked"}) {
      EXPECT_FALSE(http::download_file(base + path, destination)) << path;
      EXPECT_EQ(file_handler::read_file(destination.c_str()), "original") << path;
    }
    ASSERT_TRUE(http::download_file(base + "/at-limit", destination));
    EXPECT_EQ(std::filesystem::file_size(destination), 20U * 1024 * 1024);
  }
}  // namespace

struct DownloadFileTest: testing::TestWithParam<std::tuple<std::string, std::string>> {};

TEST_P(DownloadFileTest, Run) {
  const auto &[url, filename] = GetParam();
  const std::string test_dir = platf::appdata().string() + "/tests/";
  std::string path = test_dir + filename;
  const auto *fixture = std::getenv("SOLTSTLAN_TEST_HTTP");
  const auto source = fixture ? std::string(fixture) + "/" + filename : url;
  ASSERT_TRUE(http::download_file(source, path, CURL_SSLVERSION_TLSv1_0));
  if (fixture) {
    ASSERT_EQ(file_handler::read_file(path.c_str()), filename + "\n");
  }
}

#ifdef SUNSHINE_BUILD_FLATPAK
// requires running `npm run serve` prior to running the tests
constexpr const char *URL_1 = "http://0.0.0.0:3000/hello.txt";
constexpr const char *URL_2 = "http://0.0.0.0:3000/hello-redirect.txt";
#else
constexpr const char *URL_1 = "https://httpbin.org/base64/aGVsbG8h";
constexpr const char *URL_2 = "https://httpbin.org/redirect-to?url=/base64/aGVsbG8h";
#endif

INSTANTIATE_TEST_SUITE_P(
  DownloadFileTests,
  DownloadFileTest,
  testing::Values(
    std::make_tuple(URL_1, "hello.txt"),
    std::make_tuple(URL_2, "hello-redirect.txt")
  )
);
