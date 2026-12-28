#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string_view>

namespace crypto {
  /**
   * @brief The permissions of a client.
   */
  enum class PERM: uint32_t {
    _reserved        = 1,

    _input           = _reserved << 8,   // Input permission group
    input_controller = _input << 0,      // Allow controller input
    input_touch      = _input << 1,      // Allow touch input
    input_pen        = _input << 2,      // Allow pen input
    input_mouse      = _input << 3,      // Allow mouse input
    input_kbd        = _input << 4,      // Allow keyboard input
    _all_inputs      = input_controller | input_touch | input_pen | input_mouse | input_kbd,

    _operation       = _input << 8,      // Operation permission group
    clipboard_set    = _operation << 0,  // Allow set clipboard from client
    clipboard_read   = _operation << 1,  // Allow read clipboard from host
    file_upload      = _operation << 2,  // Allow upload files to host
    file_dwnload     = _operation << 3,  // Allow download files from host
    server_cmd       = _operation << 4,  // Allow execute server cmd
    _all_opeiations  = clipboard_set | clipboard_read | file_upload | file_dwnload | server_cmd,

    _action          = _operation << 8,  // Action permission group
    list             = _action << 0,     // Allow list apps
    view             = _action << 1,     // Allow view streams
    launch           = _action << 2,     // Allow launch apps
    _allow_view      = view | launch,    // If no view permission is granted, disconnect the device upon permission update
    _all_actions     = list | view | launch,
    // Launch implies list and view. File transfer flags are reserved in this build.
    _full_access     = launch | _all_inputs | clipboard_set | clipboard_read | server_cmd,

    _default         = view | list,      // Default permissions for new clients
    _no              = 0,                // No permissions are granted
    _all             = _all_inputs | _all_opeiations | _all_actions, // All current permissions
  };

  inline constexpr PERM
  operator&(PERM x, PERM y) {
    return static_cast<PERM>(static_cast<uint32_t>(x) & static_cast<uint32_t>(y));
  }

  inline constexpr bool
  operator!(PERM p) {
    return static_cast<uint32_t>(p) == 0;
  }

  constexpr bool may_launch(PERM grants, bool running, bool same_app, bool input_only, bool terminate) {
    if (!!(grants & PERM::launch)) {
      return true;
    }
    return !terminate && running && (same_app || input_only) && !!(grants & PERM::view);
  }

  // All copies (pending handshake, active streams and queued work) belong to
  // the same enrollment. Replacing a grant never revives old copies.
  class client_grant_t {
  public:
    client_grant_t() = default;

    explicit client_grant_t(PERM permissions):
        _permissions {std::make_shared<std::atomic<PERM>>(permissions)} {
    }

    PERM current() const {
      return _permissions ? _permissions->load() : PERM::_no;
    }

    bool may_stream() const {
      return !!(current() & PERM::_allow_view);
    }

    bool allows_stream_action(PERM required) const {
      const auto grants = current();
      return !!(grants & PERM::_allow_view) && !!required && (grants & required) == required;
    }

    void revoke() {
      if (_permissions) {
        _permissions->store(PERM::_no);
      }
    }

  private:
    std::shared_ptr<std::atomic<PERM>> _permissions;
  };

  constexpr bool grant_confirmed(PERM previous, PERM requested, bool confirmed) {
#if defined(_WIN32) && !defined(SOLTSTLAN_ENABLE_VIGEM)
    // Preserve the stored mask while requiring consent for all available actions.
    constexpr auto available = static_cast<PERM>(static_cast<uint32_t>(PERM::_full_access) & ~static_cast<uint32_t>(PERM::input_controller));
    if ((requested & available) == available && (previous & available) != available && !confirmed) {
      return false;
    }
#endif
    return (requested & PERM::_full_access) != PERM::_full_access ||
           (previous & PERM::_full_access) == PERM::_full_access || confirmed;
  }
}  // namespace crypto

namespace nvhttp {
  // Moonlight selects a numeric ID. Artemis can also supply a UUID. A
  // termination selector in either field always requires lifecycle access.
  struct app_selector_t {
    std::int64_t id;
    std::string_view uuid;

    constexpr bool matches(std::int64_t target_id, std::string_view target_uuid) const {
      return (id > 0 && id == target_id) || (!uuid.empty() && uuid == target_uuid);
    }
  };
}  // namespace nvhttp
