/**
 * @file src/httpcommon.cpp
 * @brief Definitions for common HTTP.
 */
// standard includes
#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <optional>
#include <utility>

// lib includes
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

// local includes
#include "config.h"
#include "crypto.h"
#include "file_handler.h"
#include "httpcommon.h"
#include "logging.h"
#include "network.h"
#include "utility.h"
#include "web_auth_policy.h"

namespace http {
  using namespace std::literals;
  namespace fs = std::filesystem;

  std::string unique_id;
  uuid_util::uuid_t uuid;
  net::net_e origin_web_ui_allowed;

  int init() {
    bool clean_slate = config::sunshine.flags[config::flag::FRESH_STATE];
    origin_web_ui_allowed = net::from_enum_string(config::nvhttp.origin_web_ui_allowed);

    if (clean_slate) {
      uuid = uuid_util::uuid_t::generate();
      unique_id = uuid.string();
      auto dir = std::filesystem::temp_directory_path() / "Soltstlan"sv;
      config::nvhttp.cert = (dir / ("cert-"s + unique_id)).string();
      config::nvhttp.pkey = (dir / ("pkey-"s + unique_id)).string();
    }

    if ((!fs::exists(config::nvhttp.pkey) || !fs::exists(config::nvhttp.cert)) &&
        create_creds(config::nvhttp.pkey, config::nvhttp.cert)) {
      return -1;
    }
    if (!user_creds_exist(config::sunshine.credentials_file)) {
      BOOST_LOG(info) << "Open the Web UI to set your administrator username and password"sv;
    } else if (reload_user_creds(config::sunshine.credentials_file)) {
      return -1;
    }
    return 0;
  }

  static std::optional<web_auth::derived_key_t> derive_password_key(const std::string &password, const std::string &salt, int iterations) {
    web_auth::derived_key_t key;
    if (!std::in_range<int>(password.size()) || !std::in_range<int>(salt.size()) ||
        PKCS5_PBKDF2_HMAC(
          password.data(),
          static_cast<int>(password.size()),
          reinterpret_cast<const unsigned char *>(salt.data()),
          static_cast<int>(salt.size()),
          iterations,
          EVP_sha256(),
          static_cast<int>(key.size()),
          key.data()
        ) != 1) {
      return std::nullopt;
    }
    return key;
  }

  password_match_e verify_user_password(const std::string &password, const std::string &salt, std::string_view stored) {
    const auto hash = web_auth::parse_password_hash(stored);
    if (!hash || salt.empty()) {
      return password_match_e::invalid;
    }
    if (hash->iterations == 0) {
      const auto legacy = util::hex(crypto::hash(password + salt)).to_string();
      return web_auth::constant_time_equal(legacy, hash->digest, CRYPTO_memcmp) ? password_match_e::legacy : password_match_e::invalid;
    }
    const auto key = derive_password_key(password, salt, hash->iterations);
    if (!key || !web_auth::constant_time_equal(web_auth::lowercase_hex(*key), hash->digest, CRYPTO_memcmp)) {
      return password_match_e::invalid;
    }
    return password_match_e::current;
  }

  int save_user_creds(const std::string &file, const std::string &username, const std::string &password, [[maybe_unused]] bool run_our_mouth) {
    try {
      std::array<unsigned char, 16> random_salt;
      if (username.empty() || password.empty() || RAND_bytes(random_salt.data(), static_cast<int>(random_salt.size())) != 1) {
        return -1;
      }
      const auto salt = web_auth::lowercase_hex(random_salt);
      const auto key = derive_password_key(password, salt, web_auth::pbkdf2_iterations);
      if (!key) {
        BOOST_LOG(error) << "Could not derive the administrator password hash"sv;
        return -1;
      }

      // Pairing changes need the lock only while reading and updating shared state.
      std::lock_guard file_lock(state_file_mutex);
      auto outputTree = nlohmann::json::object();
      if (fs::exists(file)) {
        std::ifstream in(file);
        in >> outputTree;
        if (!outputTree.is_object()) {
          BOOST_LOG(error) << "Cannot update malformed credential state"sv;
          return -1;
        }
      }

      outputTree["username"] = username;
      outputTree["salt"] = salt;
      outputTree["password"] = web_auth::format_password_hash(*key);
      const auto serialized = outputTree.dump(4);
      std::ofstream out;
      out.exceptions(std::ios::failbit | std::ios::badbit);
      out.open(file);
      out << serialized;
      out.close();
    } catch (const std::exception &) {
      BOOST_LOG(error) << "Could not update credentials. Check the state file and directory permissions."sv;
      return -1;
    }

    BOOST_LOG(info) << "New credentials have been created"sv;
    return 0;
  }

  bool user_creds_exist(const std::string &file) {
    std::lock_guard file_lock(state_file_mutex);
    try {
      if (!fs::exists(file)) {
        return false;
      }
      const auto state = nlohmann::json::parse(std::ifstream(file));
      // Partial or unreadable credentials must fail reload, never reopen initial setup.
      return !state.is_object() || state.contains("username") || state.contains("password") || state.contains("salt");
    } catch (const std::exception &) {
      BOOST_LOG(error) << "Could not validate administrator credential state"sv;
      return true;
    }
  }

  std::string default_windows_credentials_file(const std::string &protected_file, const std::string &state_file) {
    // An empty object in the new location must not reopen setup on an upgrade.
    // An unreadable or partial record still takes precedence and fails reload.
    if (!user_creds_exist(protected_file) && user_creds_exist(state_file)) {
      return state_file;
    }
    return protected_file;
  }

  int reload_user_creds(const std::string &file) {
    std::lock_guard file_lock(state_file_mutex);
    try {
      const auto state = nlohmann::json::parse(std::ifstream(file));
      auto username = state.at("username").get<std::string>();
      auto password = state.at("password").get<std::string>();
      auto salt = state.at("salt").get<std::string>();
      if (username.empty() || salt.empty() || !web_auth::parse_password_hash(password)) {
        BOOST_LOG(error) << "Invalid administrator credential state"sv;
        return -1;
      }
      config::sunshine.username = std::move(username);
      config::sunshine.password = std::move(password);
      config::sunshine.salt = std::move(salt);
    } catch (const std::exception &) {
      BOOST_LOG(error) << "Could not load administrator credential state"sv;
      return -1;
    }
    return 0;
  }

  int create_creds(const std::string &pkey, const std::string &cert) {
    fs::path pkey_path = pkey;
    fs::path cert_path = cert;

    auto creds = crypto::gen_creds("Sunshine Gamestream Host"sv, 2048);
    if (creds.x509.empty() || creds.pkey.empty()) {
      BOOST_LOG(error) << "Failed to generate host credentials"sv;
      return -1;
    }

    auto pkey_dir = pkey_path;
    auto cert_dir = cert_path;
    pkey_dir.remove_filename();
    cert_dir.remove_filename();

    std::error_code err_code {};
    fs::create_directories(pkey_dir, err_code);
    if (err_code) {
      BOOST_LOG(error) << "Could not create private key directory: "sv << err_code.message();
      return -1;
    }

    fs::create_directories(cert_dir, err_code);
    if (err_code) {
      BOOST_LOG(error) << "Could not create certificate directory: "sv << err_code.message();
      return -1;
    }

    if (file_handler::write_file(pkey.c_str(), creds.pkey)) {
      BOOST_LOG(error) << "Could not write the host private key"sv;
      return -1;
    }

    if (file_handler::write_file(cert.c_str(), creds.x509)) {
      BOOST_LOG(error) << "Could not write the host certificate"sv;
      return -1;
    }

    fs::permissions(pkey_path, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, err_code);

    if (err_code) {
      BOOST_LOG(error) << "Could not set private key permissions: "sv << err_code.message();
      return -1;
    }

    fs::permissions(cert_path, fs::perms::owner_read | fs::perms::group_read | fs::perms::others_read | fs::perms::owner_write, fs::perm_options::replace, err_code);

    if (err_code) {
      BOOST_LOG(error) << "Could not set certificate permissions: "sv << err_code.message();
      return -1;
    }

    return 0;
  }

  static constexpr std::size_t max_download_size = 20 * 1024 * 1024;

  // Also enforce the limit on chunked responses with older libcurl versions.
  static std::size_t receive_download(char *data, std::size_t size, std::size_t count, void *context) {
    auto &contents = *static_cast<std::string *>(context);
    if (size == 0 || count > (max_download_size - contents.size()) / size) {
      return 0;
    }
    try {
      contents.append(data, size * count);
      return size * count;
    } catch (const std::exception &) {
      return 0;
    }
  }

  bool download_file(const std::string &url, const std::string &file, long ssl_version) {
    util::safe_ptr<CURL, curl_easy_cleanup> curl {curl_easy_init()};
    if (!curl) {
      BOOST_LOG(error) << "Couldn't create CURL instance";
      return false;
    }

    std::string contents;
    const auto set_option = [&](CURLoption option, auto value) {
      return curl_easy_setopt(curl.get(), option, value) == CURLE_OK;
    };
    if (url.contains('\0') ||
#if LIBCURL_VERSION_NUM >= 0x075500
        !set_option(CURLOPT_PROTOCOLS_STR, "http,https") ||
#else
        !set_option(CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTP | CURLPROTO_HTTPS)) ||
#endif
#ifdef _WIN32
        !set_option(CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_NATIVE_CA)) ||
#endif
        !set_option(CURLOPT_SSLVERSION, std::max<long>(ssl_version, CURL_SSLVERSION_TLSv1_2)) ||
        !set_option(CURLOPT_CONNECTTIMEOUT, 10L) ||
        !set_option(CURLOPT_TIMEOUT, 30L) ||
        !set_option(CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(max_download_size)) ||
        !set_option(CURLOPT_FAILONERROR, 1L) ||
        !set_option(CURLOPT_URL, url.c_str()) ||
        !set_option(CURLOPT_WRITEFUNCTION, receive_download) ||
        !set_option(CURLOPT_WRITEDATA, &contents)) {
      BOOST_LOG(error) << "Could not configure the download"sv;
      return false;
    }

    const auto result = curl_easy_perform(curl.get());
    if (result != CURLE_OK) {
      BOOST_LOG(error) << "Download failed with curl code "sv << result;
      return false;
    }

    // Open the destination only after a successful, bounded transfer.
    const auto directory = file_handler::get_parent_directory(file);
    if (!directory.empty() && !file_handler::make_directory(directory)) {
      BOOST_LOG(error) << "Could not create download directory"sv;
      return false;
    }
    std::ofstream out(file, std::ios::binary);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    out.close();
    if (!out) {
      BOOST_LOG(error) << "Could not write the download destination"sv;
      return false;
    }
    return true;
  }

  std::string url_escape(const std::string &url) {
    char *string = curl_easy_escape(nullptr, url.c_str(), static_cast<int>(url.length()));
    std::string result(string);
    curl_free(string);
    return result;
  }

  std::string url_get_host(const std::string &url) {
    util::safe_ptr<CURLU, curl_url_cleanup> curlu {curl_url()};
    if (!curlu || url.contains('\0') || curl_url_set(curlu.get(), CURLUPART_URL, url.c_str(), CURLU_DISALLOW_USER) != CURLUE_OK) {
      return {};
    }
    char *host = nullptr;
    if (curl_url_get(curlu.get(), CURLUPART_HOST, &host, 0) != CURLUE_OK) {
      return {};
    }
    auto cleanup = util::fail_guard([host]() {
      curl_free(host);
    });
    return host;
  }
}  // namespace http
