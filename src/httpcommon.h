/**
 * @file src/httpcommon.h
 * @brief Declarations for common HTTP.
 */
#pragma once

#include <mutex>
#include <string>
#include <string_view>

// lib includes
#include <curl/curl.h>

// local includes
#include "network.h"
#include "thread_safe.h"
#include "uuid.h"

namespace http {
  // Pairings and administrator credentials can share one JSON file.
  // Keep each read-modify-write operation together across the two servers.
  inline std::mutex state_file_mutex;

  int init();
  int create_creds(const std::string &pkey, const std::string &cert);

  enum class password_match_e {
    invalid,
    legacy,
    current
  };

  password_match_e verify_user_password(const std::string &password, const std::string &salt, std::string_view stored);
  bool user_creds_exist(const std::string &file);
  std::string default_windows_credentials_file(const std::string &protected_file, const std::string &state_file);
  int save_user_creds(
    const std::string &file,
    const std::string &username,
    const std::string &password,
    bool run_our_mouth = false
  );

  int reload_user_creds(const std::string &file);
  bool download_file(const std::string &url, const std::string &file, long ssl_version = CURL_SSLVERSION_TLSv1_2);
  std::string url_escape(const std::string &url);
  std::string url_get_host(const std::string &url);

  extern std::string unique_id;
  extern uuid_util::uuid_t uuid;
  extern net::net_e origin_web_ui_allowed;

}  // namespace http
