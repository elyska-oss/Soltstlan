/**
 * @file src/physical_display.cpp
 * @brief Host-side coordination for an explicitly paired TV and dummy plug.
 */
#include "physical_display.h"

#include "config.h"
#include "display_device.h"
#include "logging.h"
#include "physical_display_policy.h"
#include "platform/common.h"
#include "platform/windows/dpi_scale.h"
#include "platform/windows/physical_audio.h"
#include "process.h"
#include "rtsp.h"

#include <nlohmann/json.hpp>
#include <windows.h>

#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>

namespace physical_display {
  using namespace std::chrono_literals;
  using Json = nlohmann::json;

  namespace {
    Json mode_json(const Mode &m) {
      return {{"width", m.width}, {"height", m.height}, {"millihertz", m.millihertz}};
    }

    Json profile_json(const Profile &p) {
      return {
        {"tvId", p.tv}, {"plugId", p.plug}, {"hotkey", p.hotkey},
        {"locked", p.locked}, {"hdr", p.hdr}, {"local", mode_json(p.local)},
        {"localHdr", p.local_hdr ? Json(*p.local_hdr) : Json(nullptr)}
      };
    }

    Profile read_profile(const Json &row) {
      Profile p;
      row.at("tvId").get_to(p.tv);
      row.at("plugId").get_to(p.plug);
      row.at("hotkey").get_to(p.hotkey);
      row.at("locked").get_to(p.locked);
      row.at("hdr").get_to(p.hdr);
      const auto &m = row.at("local");
      p.local = {m.at("width").get<unsigned>(), m.at("height").get<unsigned>(), m.at("millihertz").get<unsigned>()};
      if (!row.at("localHdr").is_null()) p.local_hdr = row.at("localHdr").get<bool>();
      if (p != Profile {} && (!p.valid() || !p.local.width || !p.local.height || !p.local.millihertz)) {
        throw std::runtime_error("Invalid TV profile");
      }
      return p;
    }

    // Only ever write below the existing host configuration directory.
    struct WindowsPort {
      std::filesystem::path path;
      std::vector<Device> cached;
      Time expires {};
      bool audio_saved {};
      Time audio_deadline {};

      Time now() const {
        return Clock::now();
      }

      const std::vector<Device> &enumerate() {
        if (now() >= expires) {
          cached = physical_outputs::enumerate();
          expires = now() + 900ms;
        }
        return cached;
      }

      bool apply(const std::string &id, const Mode &mode, std::optional<bool> hdr) {
        expires = {};
        return physical_outputs::apply(id, mode, hdr);
      }

      bool claim() const {
        // Do not discard a pending restore from the legacy display manager.
        const auto legacy = path.parent_path() / "display_device.state";
        std::error_code ec;
        if (std::filesystem::exists(legacy, ec) && std::filesystem::file_size(legacy, ec) != 0) return false;
        return !ec && display_device::reset_persistence();
      }

      bool apply_plug(const std::string &id, const Mode &mode, bool hdr) {
        if (config::audio.stream) {
          physical_audio::remember();
          audio_saved = true;
          audio_deadline = {};
        }
        return apply(id, mode, hdr);
      }

      void restore_audio() {
        if (!audio_saved) return;
        if (audio_deadline == Time {}) audio_deadline = now() + 15s;
        if (physical_audio::restore()) {
          audio_saved = false;
        } else if (now() >= audio_deadline) {
          physical_audio::clear();
          audio_saved = false;
          BOOST_LOG(warning) << "The original audio output did not return after display restoration.";
        }
      }

      bool verified(const std::string &id, const std::string &display) {
        return physical_outputs::verified(id, display);
      }

      bool save(const Profile &p, const std::optional<Profile> &pending) const {
        Json data = {{"version", 1}, {"profile", profile_json(p)}};
        if (pending) data["rollback"] = profile_json(*pending);
        const auto bytes = data.dump(2);
        auto tmp = path;
        tmp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64());
        HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        DWORD count {};
        const bool written = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &count, nullptr) &&
                             count == bytes.size() && FlushFileBuffers(file);
        CloseHandle(file);
        if (written && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        DeleteFileW(tmp.c_str());
        return false;
      }
    };

    // Launch and takeover use the RTSP admission mutex before state_mutex.
    // Never join a streaming thread or acquire a session slot under state_mutex.
    WindowsPort port;
    Router<WindowsPort> route {port};
    std::mutex state_mutex;
    std::atomic_bool managed {}, denied {}, allowed {true}, finishing {};
    std::atomic_uint hotkey_vk {};
    Time pending_until {};
    std::string preview_id;
    std::string registered_key;

    void publish() {
      if (route.capture.empty()) {
        finishing = false;
        pending_until = {};
        port.restore_audio();
      }
      denied = route.blocked();
      managed = route.managed();
      allowed = !route.managed() || (!route.blocked() && !route.capture.empty() && !route.reconnecting && !finishing);
    }

    void finish_locked() {
      allowed = false;
      pending_until = {};
      if (!route.capture.empty()) {
        platf::dpi_scale::revert();
      }
      route.finish();
      finishing = false;
      publish();
    }

    Json failure(const std::string &error) {
      return {{"status", false}, {"error", error}};
    }

    Json snapshot() {
      const auto &devices = port.enumerate();
      const auto &p = route.preview ? *route.preview : route.profile;
      Json out = profile_json(p);
      out["status"] = true;
      out["enabled"] = route.managed();
      out["hotkeyActive"] = !registered_key.empty() && registered_key == p.hotkey;
      out["phase"] = route.phase(devices);
      out["seconds"] = route.preview || route.reconnecting ?
                         std::max<std::int64_t>(0, std::chrono::ceil<std::chrono::seconds>(route.deadline - port.now()).count()) : 0;
      out["previewId"] = route.preview ? preview_id : "";
      out["issue"] = route.issue;
      out["audioUnavailable"] = !route.capture.empty() && config::audio.stream && !physical_audio::available();
      out["capture"] = allowed ? route.capture : "";
      out["requested"] = mode_json(route.request.requested);
      out["requested"]["hdr"] = route.request.hdr;
      out["devices"] = Json::array();
      for (const auto &device : devices) {
        Json modes = Json::array();
        for (const auto &mode : device.modes) modes.push_back(mode_json(mode));
        out["devices"].push_back({
          {"id", device.id}, {"name", device.name}, {"connector", device.connector}, {"display", device.display},
          {"active", device.active}, {"primary", device.primary}, {"mode", mode_json(device.mode)},
          {"signal", mode_json(device.signal)}, {"hdr", device.hdr ? Json(*device.hdr) : Json(nullptr)},
          {"modes", std::move(modes)}
        });
      }
      return out;
    }

    // Called with admission serialized. Stop and join before exposing the TV.
    void stop_viewers() {
      allowed = false;
      rtsp_stream::terminate_sessions();
    }

    void monitor_once() {
      std::unique_lock admission {rtsp_stream::authorization_mutex, std::try_to_lock};
      if (!admission) return;
      std::unique_lock state {state_mutex};
      if (!route.managed()) return;
      if (route.capture.empty()) {
        if (route.can_skip_idle() && !port.audio_saved && port.expires != Time {}) {
          const auto *tv = find_unique(port.cached, route.profile.tv);
          if (only(port.cached, tv) && physical_outputs::unchanged_local_output(*tv)) return;
        }
        route.idle();
        publish();
        return;
      }
      const bool lost = !port.verified(route.profile.plug, route.capture);
      const bool expired = route.reconnecting && port.now() >= route.deadline;
      const bool pending = pending_until != Time {} && port.now() >= pending_until;
      if (!lost && !expired && !pending && !finishing) return;
      state.unlock();
      if (lost || finishing || expired) {
        stop_viewers();
      } else if (rtsp_stream::session_count()) {
        std::lock_guard lock {state_mutex};
        pending_until = {};
        return;
      }
      state.lock();
      finish_locked();
      if (lost) route.issue = "capture_lost";
    }

    void watch(std::stop_token stop) {
      // RegisterHotKey with a null HWND belongs to this worker's message queue.
      constexpr int key_id = 0x531;
      Time next {};
      Time retry_key {};
      while (!stop.stop_requested()) {
        try {
          if (port.now() >= next || finishing) {
            if (managed) monitor_once();
            std::lock_guard state {state_mutex};
            if (!managed) port.restore_audio();
            const auto &desired = route.profile.hotkey;
            if (desired != registered_key && (registered_key.size() || port.now() >= retry_key)) {
              if (!registered_key.empty()) UnregisterHotKey(nullptr, key_id);
              hotkey_vk = 0;
              registered_key.clear();
              if (!desired.empty()) {
                if (RegisterHotKey(nullptr, key_id, MOD_NOREPEAT | MOD_CONTROL | MOD_ALT | MOD_SHIFT, desired.back())) {
                  registered_key = desired;
                  hotkey_vk = desired.back();
                } else {
                  retry_key = port.now() + 10s;
                }
              }
            }
            next = port.now() + 1s;
          }
          MSG msg {};
          while (PeekMessageW(&msg, nullptr, WM_HOTKEY, WM_HOTKEY, PM_REMOVE)) {
            if (msg.wParam == key_id && managed) {
              // The recovery chord must also work when there is no visible desktop.
              command({{"action", "lock"}, {"takeover", true}});
            }
          }
        } catch (const std::exception &err) {
          BOOST_LOG(error) << "Display recovery failed: " << err.what();
          if (managed) {
            allowed = false;
            finishing = true;
          }
        }
        std::this_thread::sleep_for(100ms);
      }
      std::lock_guard state {state_mutex};
      if (!registered_key.empty()) UnregisterHotKey(nullptr, key_id);
      hotkey_vk = 0;
      registered_key.clear();
    }

    class Guard: public platf::deinit_t {
    public:
      std::jthread worker {watch};
      ~Guard() override {
        worker.request_stop();
        worker.join();
        std::lock_guard state {state_mutex};
        if (route.preview) route.cancel();
        if (!route.capture.empty()) finish_locked();
        port.restore_audio();
        physical_audio::clear();
      }
    };
  }  // namespace

  std::unique_ptr<platf::deinit_t> init() {
    {
      std::lock_guard state {state_mutex};
      port.path = platf::appdata() / "physical-display.json";
      try {
        if (std::filesystem::exists(port.path)) {
          const auto data = Json::parse(std::ifstream(port.path));
          if (data.at("version") != 1) throw std::runtime_error("Unsupported TV profile");
          route.profile = read_profile(data.at("profile"));
          if (data.contains("rollback")) {
            route.preview = read_profile(data.at("rollback"));
            if (!route.preview->enabled()) throw std::runtime_error("Incomplete rollback");
            route.cancel();
            if (route.preview) preview_id = std::to_string(GetTickCount64());
          }
          route.idle();
        }
      } catch (const std::exception &) {
        route.profile = {};
        route.preview.reset();
        route.damaged = true;
        route.issue = "invalid";
        BOOST_LOG(error) << "Cannot load physical display profile. Streaming blocked until repaired or disabled.";
      }
      publish();
    }
    return std::make_unique<Guard>();
  }

  Json status() {
    std::lock_guard state {state_mutex};
    return snapshot();
  }

  Json command(const Json &body) {
    if (!body.is_object() || !body.contains("action") || !body["action"].is_string()) return failure("invalid");
    const auto action = body.at("action").get<std::string>();
    std::lock_guard admission {rtsp_stream::authorization_mutex};
    const bool active = rtsp_stream::session_count() > 0;
    if (action == "preview" && !enabled() && proc::proc.running() > 0) return failure("busy");
    std::unique_lock state {state_mutex};
    std::string error;
    port.expires = {};
    try {
      if (action == "lock" || action == "auto") {
        if (!route.profile.enabled() || route.preview) return failure("unavailable");
        const bool lock = action == "lock";
        if (lock && (active || !route.capture.empty())) {
          if (!body.value("takeover", false)) return failure("takeover_required");
          state.unlock();
          stop_viewers();
          state.lock();
        }
        if (lock && !route.capture.empty()) {
          platf::dpi_scale::revert();
        }
        error = route.lock(lock);
        if (lock) {
          if (!error.empty()) finish_locked();
          pending_until = {};
          finishing = false;
        }
      } else if (active || !route.capture.empty()) {
        return failure("busy");
      } else if (action == "identify") {
        if (!physical_outputs::identify()) error = "unavailable";
      } else if (action == "preview") {
        Profile candidate;
        body.at("tvId").get_to(candidate.tv);
        body.at("plugId").get_to(candidate.plug);
        body.at("hotkey").get_to(candidate.hotkey);
        body.at("hdr").get_to(candidate.hdr);
        if (!candidate.valid() || candidate.tv.size() > 256 || candidate.plug.size() > 256) return failure("invalid");
        if (route.preview) return failure("busy");
        error = route.test(std::move(candidate));
        if (route.preview) preview_id = std::to_string(GetTickCount64());
      } else if (action == "confirm" || action == "cancel") {
        if (!route.preview || preview_id.empty() || body.value("previewId", "") != preview_id) return failure("no_preview");
        error = action == "confirm" ? route.confirm() : route.cancel();
      } else if (action == "disable") {
        error = route.disable();
      } else {
        return failure("invalid");
      }
    } catch (const Json::exception &) {
      return failure("invalid");
    }
    publish();
    if (!error.empty()) return failure(error);
    return snapshot();
  }

  void tray_action(bool lock) {
    Json body = {{"action", lock ? "lock" : "auto"}};
    auto result = command(body);
    if (result.value("error", "") == "takeover_required") {
      if (MessageBoxW(nullptr, L"Disconnect remote viewers and return this desktop to the TV?", L"Soltstlan",
                      MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2 | MB_SETFOREGROUND) != IDYES) return;
      body["takeover"] = true;
      result = command(body);
    }
    if (!result.value("status", false)) {
      MessageBoxW(nullptr, L"Check the TV and dummy plug settings in the Soltstlan management page.",
                  L"Soltstlan", MB_OK | MB_ICONWARNING);
    }
  }

  bool enabled() {
    return managed.load();
  }

  bool blocked() {
    return denied.load();
  }

  bool prepare(rtsp_stream::launch_session_t &session, bool additional) {
    std::lock_guard state {state_mutex};
    if (!route.managed()) return true;
    if (route.blocked() || session.virtual_display || session.input_only || session.width < 1 ||
        session.height < 1 || session.fps < 1) return false;
    auto video = config::video;
    video.dd.configuration_option = config::video_t::dd_t::config_option_e::ensure_only_display;
    video.output_name = route.profile.plug;
    const auto parsed = display_device::parse_configuration(video, session);
    const auto *cfg = std::get_if<display_device::SingleDisplayConfiguration>(&parsed);
    if (!cfg) return false;

    Request req;
    req.requested = {static_cast<unsigned>(session.width), static_cast<unsigned>(session.height), static_cast<unsigned>(session.fps)};
    req.hdr = session.enable_hdr;
    if (cfg->m_resolution) {
      req.desktop.width = cfg->m_resolution->m_width;
      req.desktop.height = cfg->m_resolution->m_height;
    }
    if (cfg->m_refresh_rate) {
      if (const auto *rate = std::get_if<display_device::Rational>(&*cfg->m_refresh_rate)) {
        req.desktop.millihertz = physical_outputs::detail::millihertz(rate->m_numerator, rate->m_denominator);
      } else {
        const auto value = std::get<double>(*cfg->m_refresh_rate);
        if (!(value > 0 && value <= 1000)) return false;
        req.desktop.millihertz = static_cast<unsigned>(std::round(value * 1000));
      }
      if (!req.desktop.millihertz) return false;
    }
    if (finishing && !additional) finish_locked();
    port.expires = {};
    const auto error = route.start(req, additional);
    publish();
    if (!error.empty()) {
      BOOST_LOG(warning) << "Physical display request denied: " << error;
      return false;
    }
    const int effective_dpi = platf::dpi_scale::effective_dpi_scale(config::video.dd.dpi_scale, session.dpi_scale);
    if (effective_dpi > 0) {
      const auto &target_display = !route.capture.empty() ? route.capture : route.profile.plug;
      platf::dpi_scale::apply(target_display, effective_dpi, true);
    } else {
      platf::dpi_scale::revert();
    }
    session.display_generation = route.generation;
    if (!additional) pending_until = port.now() + config::stream.ping_timeout + 2s;
    return true;
  }

  void pending() {
    if (!managed) return;
    std::lock_guard state {state_mutex};
    if (pending_until != Time {}) pending_until = port.now() + config::stream.ping_timeout + 2s;
  }

  bool admit(const rtsp_stream::launch_session_t &session) {
    std::lock_guard state {state_mutex};
    if (!route.managed()) return session.display_generation == 0;
    if (!allowed || route.capture.empty() || route.generation != session.display_generation ||
        !port.verified(route.profile.plug, route.capture)) return false;
    pending_until = {};
    return true;
  }

  std::string capture_name() {
    std::lock_guard state {state_mutex};
    return route.capture;
  }

  bool verify_capture(const std::string &display) {
    if (!managed) return true;
    std::lock_guard state {state_mutex};
    // A startup probe may inspect displays without a client. Admission still
    // requires a generation bound to a verified, single plug-only topology.
    if (route.capture.empty()) return !route.damaged && !route.preview;
    return allowed && display == route.capture && port.verified(route.profile.plug, display);
  }

  bool media_allowed() {
    return allowed.load();
  }

  bool takeover_key(unsigned vk) {
    return vk && hotkey_vk.load() == vk;
  }

  void disconnected() {
    if (!managed) return;
    std::lock_guard state {state_mutex};
    route.disconnect();
    pending_until = {};
    publish();
  }

  void finished() {
    if (!managed) return;
    std::lock_guard state {state_mutex};
    if (!route.capture.empty()) {
      finishing = true;
      allowed = false;
    }
  }
}  // namespace physical_display
