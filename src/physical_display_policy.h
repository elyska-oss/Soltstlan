/**
 * @file src/physical_display_policy.h
 * @brief Serialized TV and plug transitions shared by the Windows host and deterministic tests.
 */
#pragma once

#include "platform/windows/physical_outputs.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

namespace physical_display {
  using physical_outputs::Device;
  using physical_outputs::Mode;
  using Clock = std::chrono::steady_clock;
  using Time = Clock::time_point;

  struct Profile {
    std::string tv, plug, hotkey;
    bool locked {}, hdr {};
    Mode local;
    std::optional<bool> local_hdr;

    bool enabled() const {
      return !tv.empty();
    }

    bool valid() const {
      return !tv.empty() && !plug.empty() && tv != plug &&
             (hotkey.empty() || (hotkey.starts_with("Ctrl+Alt+Shift+") && hotkey.size() == 16 &&
               hotkey.back() >= 'A' && hotkey.back() <= 'Z'));
    }

    bool operator==(const Profile &) const = default;
  };

  struct Request {
    Mode requested, desktop;
    bool hdr {};
    bool operator==(const Request &) const = default;
  };

  inline const Device *find_unique(const std::vector<Device> &devices, const std::string &id) {
    const Device *result {};
    for (const auto &device : devices) {
      if (!id.empty() && device.id == id) {
        if (result) {
          return nullptr;
        }
        result = &device;
      }
    }
    return result;
  }

  inline bool only(const std::vector<Device> &devices, const Device *device) {
    return device && device->active && !device->display.empty() &&
           std::count_if(devices.begin(), devices.end(), [](const auto &d) { return d.active; }) == 1;
  }

  // Callers serialize writes. The port supplies display I/O and durable profile
  // storage. Streaming must be quiescent before any local topology change.
  template<class Port>
  class Router {
  public:
    explicit Router(Port &port):
        port {port} {
    }

    Profile profile;
    std::optional<Profile> preview;
    std::string capture;
    Request request;
    std::string issue;
    std::uint64_t generation {};
    bool damaged {};
    bool reconnecting {};
    Time deadline {};

    bool managed() const {
      return damaged || profile.enabled() || preview.has_value();
    }

    bool blocked() const {
      return damaged || profile.locked || preview.has_value();
    }

    std::string phase(const std::vector<Device> &devices) const {
      if (preview) return "preview";
      if (damaged) return "error";
      if (!profile.enabled()) return "off";
      if (reconnecting) return "reconnecting";
      if (!capture.empty()) return "streaming";
      if (only(devices, find_unique(devices, profile.tv))) return "tv";
      if (only(devices, find_unique(devices, profile.plug))) return "standby";
      return "waiting";
    }

    bool can_disable() const {
      return capture.empty() && (!preview || !issue.empty());
    }

    // The UI may have refreshed the display list after Windows reactivated
    // the TV, before idle() restored its saved timing and HDR state.
    bool can_skip_idle() const {
      return !preview && !damaged && issue.empty() && !standby && !restore_pending;
    }

    // The recovery journal is written before the first switch. A process exit
    // during preview must not commit a binding the owner never confirmed.
    std::string test(Profile candidate) {
      if (!candidate.valid()) return "invalid";
      if (!capture.empty() || preview) return "busy";
      const auto devices = port.enumerate();
      const auto *tv = find_unique(devices, candidate.tv);
      const auto *plug = find_unique(devices, candidate.plug);
      if (!tv || !plug) return "missing";
      if (!only(devices, tv) || !tv->mode.width || !tv->mode.height || !tv->mode.millihertz) {
        return "initial_tv_only";
      }
      if (!tv->restorable) return "tv_mode";
      candidate.local = tv->mode;
      candidate.local_hdr = tv->hdr;
      candidate.locked = profile.locked;
      if (!port.claim()) return "busy";
      if (!port.save(profile, candidate)) return "save_failed";
      preview = candidate;
      bool ok = port.apply_plug(candidate.plug, {}, false);
      if (ok) {
        const auto active = port.enumerate();
        ok = only(active, find_unique(active, candidate.plug));
      }
      if (!restore_preview() || !ok) {
        cancel();
        return "apply_failed";
      }
      deadline = port.now() + std::chrono::seconds {15};
      issue.clear();
      return {};
    }

    std::string confirm() {
      if (!preview || !issue.empty()) return "no_preview";
      if (port.now() >= deadline) {
        cancel();
        return "no_preview";
      }
      const auto devices = port.enumerate();
      if (!only(devices, find_unique(devices, preview->tv)) || !find_unique(devices, preview->plug)) {
        cancel();
        return "missing";
      }
      if (!port.save(*preview, std::nullopt)) return "save_failed";
      profile = *preview;
      preview.reset();
      standby = restore_pending = false;
      damaged = false;
      issue.clear();
      return {};
    }

    std::string cancel() {
      if (!preview) return "no_preview";
      if (!restore_preview()) {
        deadline = port.now() + std::chrono::seconds {5};
        issue = "apply_failed";
        return issue;
      }
      if (!port.save(profile, std::nullopt)) {
        deadline = port.now() + std::chrono::seconds {5};
        issue = "save_failed";
        return issue;
      }
      preview.reset();
      issue.clear();
      return {};
    }

    std::string disable() {
      if (!can_disable()) return "busy";
      if (!port.save({}, std::nullopt)) return "save_failed";
      profile = {};
      preview.reset();
      standby = restore_pending = false;
      damaged = false;
      issue.clear();
      return {};
    }

    std::string lock(bool value) {
      if (!profile.enabled() || preview) return "unavailable";
      Profile next = profile;
      next.locked = value;
      if (!port.save(next, std::nullopt)) return "save_failed";
      profile = next;
      if (value) finish();
      return {};
    }

    // start() is called only for an authorized launch. Additional viewers
    // share the negotiated mode and never reconfigure an active session.
    std::string start(const Request &req, bool additional) {
      if (!profile.enabled() || blocked()) return "locked";
      if (req.hdr && !profile.hdr) return "hdr_unsupported";
      if (additional || (!capture.empty() && !reconnecting)) {
        if (capture.empty() || request != req || !port.verified(profile.plug, capture)) return "busy";
        return {};
      }
      if (reconnecting && request == req && port.verified(profile.plug, capture)) {
        reconnecting = false;
        ++generation;
        return {};
      }

      auto devices = port.enumerate();
      const auto *tv = find_unique(devices, profile.tv);
      if (!find_unique(devices, profile.plug)) return issue = "missing";
      if (tv && tv->active && !tv->restorable) return issue = "tv_mode";
      // Preserve edits the owner made locally, never a standby plug layout.
      if (only(devices, tv) && !standby && !restore_pending && tv->mode.width && tv->mode.height && tv->mode.millihertz) {
        auto next = profile;
        next.local = tv->mode;
        next.local_hdr = tv->hdr;
        if (profile != next) {
          if (!port.save(next, std::nullopt)) return issue = "save_failed";
          profile = next;
        }
      }
      if (!port.apply_plug(profile.plug, req.desktop, req.hdr)) {
        finish();
        return issue = req.hdr ? "hdr_unsupported" : "unsupported";
      }
      devices = port.enumerate();
      const auto *plug = find_unique(devices, profile.plug);
      if (!only(devices, plug) || !port.verified(profile.plug, plug->display) ||
          plug->hdr.value_or(false) != req.hdr) {
        finish();
        return issue = "apply_failed";
      }
      capture = plug->display;
      request = req;
      reconnecting = false;
      issue.clear();
      ++generation;
      return {};
    }

    void disconnect() {
      if (capture.empty() || reconnecting) return;
      reconnecting = true;
      ++generation;
      deadline = port.now() + std::chrono::seconds {15};
    }

    void finish() {
      capture.clear();
      request = {};
      reconnecting = false;
      ++generation;
      idle(true);
    }

    // A TV which reappears in standby takes precedence only while idle.
    // Avoid touching a working TV's mode while its owner is playing locally.
    void idle(bool restore = false) {
      if (preview) {
        if (port.now() >= deadline) cancel();
        return;
      }
      if (!profile.enabled() || !capture.empty() || damaged) return;
      restore_pending |= restore;
      const auto devices = port.enumerate();
      const auto *tv = find_unique(devices, profile.tv);
      const auto *plug = find_unique(devices, profile.plug);
      if (!tv && !plug) {
        issue = "missing";
        return;
      }
      const auto *target = tv ? tv : plug;
      if (!only(devices, target) || (tv && (restore_pending || standby))) {
        const auto &id = tv ? profile.tv : profile.plug;
        restore_pending = true;
        if (!port.apply(id, tv ? profile.local : Mode {}, tv ? profile.local_hdr : std::nullopt)) {
          issue = "apply_failed";
          return;
        }
        const auto actual = port.enumerate();
        if (!only(actual, find_unique(actual, id))) {
          issue = "apply_failed";
          return;
        }
        if (issue == "apply_failed") issue.clear();
      }
      standby = !tv;
      restore_pending = standby;
      if (issue == "missing" && plug) issue.clear();
    }

  private:
    Port &port;
    bool standby {};
    bool restore_pending {};

    bool restore_preview() {
      if (!port.apply(preview->tv, preview->local, preview->local_hdr)) return false;
      const auto devices = port.enumerate();
      return only(devices, find_unique(devices, preview->tv));
    }
  };
}  // namespace physical_display
