/**
 * @file src/rtsp.h
 * @brief Declarations for RTSP streaming.
 */
#pragma once

// standard includes
#include <atomic>
#include <iosfwd>
#include <string_view>
#include <unordered_map>
#include <memory>
#include <mutex>
#include <list>
#include <optional>

// local includes
#include "crypto.h"
#include "thread_safe.h"

#ifdef _WIN32
  #include <windows.h>
#endif

// Resolve circular dependencies
namespace stream {
  struct session_t;
}

namespace rtsp_stream {
  constexpr auto RTSP_SETUP_PORT = 21;

  // Serialize enrollment changes with HTTPS actions and RTSP admission.
  inline std::mutex authorization_mutex;
  void revoke_sessions(std::string_view uuid);

  struct launch_session_t {
    uint32_t id;

    crypto::aes_t gcm_key;
    crypto::aes_t iv;

    std::string av_ping_payload;
    uint32_t control_connect_data;

    std::string device_name;
    std::string unique_id;
    crypto::client_grant_t grant;

    bool input_only;
    bool host_audio;
    int width;
    int height;
    int fps;
    int gcmap;
    int surround_info;
    std::string surround_params;
    bool continuous_audio;
    bool enable_hdr;
    bool enable_sops;
    bool virtual_display;
    uint32_t scale_factor;
    int dpi_scale {-1};
    double mouse_sensitivity {0.0};

    std::optional<crypto::cipher::gcm_t> rtsp_cipher;
    std::string rtsp_url_scheme;
    uint32_t rtsp_iv_counter;

    std::list<crypto::command_entry_t> client_do_cmds;
    std::list<crypto::command_entry_t> client_undo_cmds;

  #ifdef _WIN32
    GUID display_guid{};
    std::uint64_t display_generation {};
  #endif
  };

  // SDP attribute views borrow the ANNOUNCE payload for the request lifetime.
  using sdp_attributes_t = std::unordered_map<std::string_view, std::string_view>;
  void describe_encryption(std::ostream &out, int encryption_mode);
  sdp_attributes_t parse_announce_attributes(std::string_view payload);
  std::uint32_t announced_encryption(const sdp_attributes_t &args);
  bool media_encryption_allowed(int mode, const launch_session_t &session, std::uint32_t enabled);

  // A single pending handshake owns the RTSP listener until connected or expired.
  [[nodiscard]] bool launch_session_raise(std::shared_ptr<launch_session_t> launch_session);

  /**
   * @brief Clear state for the specified launch session.
   * @param launch_session_id The ID of the session to clear.
   */
  void launch_session_clear(uint32_t launch_session_id);

  /**
   * @brief Get the number of active sessions.
   * @return Count of active sessions.
   */
  int session_count();

  std::shared_ptr<stream::session_t>
  find_session(const std::string_view& uuid);

  std::list<std::string>
  get_all_session_uuids();

  /**
   * @brief Terminates all running streaming sessions.
   */
  void terminate_sessions();

  /**
   * @brief Runs the RTSP server loop.
   */
  void start();
}  // namespace rtsp_stream
