/**
 * @file src/physical_display.h
 * @brief Opt-in single-output routing for Windows TV and dummy plug hosts.
 */
#pragma once

#ifdef _WIN32
  #include <cstdint>
  #include <memory>
  #include <string>
  #include <nlohmann/json_fwd.hpp>

namespace platf {
  class deinit_t;
}
namespace rtsp_stream {
  struct launch_session_t;
}

namespace physical_display {
  [[nodiscard]] std::unique_ptr<platf::deinit_t> init();
  nlohmann::json status();
  nlohmann::json command(const nlohmann::json &body);
  void tray_action(bool lock);

  bool enabled();
  bool blocked();
  // Called under RTSP authorization, after authentication and before probing.
  bool prepare(rtsp_stream::launch_session_t &session, bool additional);
  void pending();
  bool admit(const rtsp_stream::launch_session_t &session);
  std::string capture_name();
  bool verify_capture(const std::string &display);
  bool media_allowed();
  bool takeover_key(unsigned vk);
  void disconnected();
  void finished();
}  // namespace physical_display
#endif
