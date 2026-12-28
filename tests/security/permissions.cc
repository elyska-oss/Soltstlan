#include "src/permissions.h"
#include <cassert>
#include <array>

using crypto::PERM;

int main() {
  // Use isolated app selectors, including mixed launch/terminate requests.
  constexpr auto termination = "E16CBE1B-295D-4632-9A76-EC4180C857D3";
  auto authorize = [](PERM grants, nvhttp::app_selector_t request) {
    return crypto::may_launch(grants, true, request.matches(1, "game"), request.matches(2, "input"),
                              request.matches(3, termination));
  };
  assert(authorize(PERM::_default, {1, ""}));  // Moonlight ID
  assert(authorize(PERM::_default, {0, "game"}));  // Artemis UUID
  assert(!authorize(PERM::view, {1, termination}));
  assert(!authorize(PERM::view, {3, "game"}));
  assert(!authorize(PERM::view, {2, termination}));
  assert(!authorize(PERM::view, {3, "input"}));
  assert(authorize(PERM::launch, {3, termination}));

  for (auto grants : {PERM::_no, PERM::list, PERM::view, PERM::_default, PERM::launch, PERM::_all}) {
    const bool launch = grants == PERM::launch || grants == PERM::_all;
    const bool view = launch || grants == PERM::view || grants == PERM::_default;
    for (bool same : {false, true}) {
      for (bool input : {false, true}) {
        assert(crypto::may_launch(grants, true, same, input, true) == launch);
        assert(crypto::may_launch(grants, false, same, input, false) == launch);
        assert(crypto::may_launch(grants, true, same, input, false) == (launch || (view && (same || input))));
      }
    }
  }
  constexpr std::array independent {PERM::input_mouse, PERM::input_kbd, PERM::input_controller,
    PERM::input_touch, PERM::input_pen, PERM::clipboard_set, PERM::clipboard_read, PERM::server_cmd,
    PERM::file_upload, PERM::file_dwnload};
  for (auto bit : independent) {
    assert(!(PERM::_default & bit));
    for (auto other : independent) {
      const crypto::client_grant_t device {static_cast<PERM>(static_cast<uint32_t>(bit) | static_cast<uint32_t>(PERM::view))};
      assert(device.allows_stream_action(other) == (bit == other));
      assert(!crypto::client_grant_t {bit}.allows_stream_action(other));
    }
  }
  // All active copies, pending admission and queued work share the original grant.
  crypto::client_grant_t device {PERM::_all};
  const auto pending = device;
  const auto active = device;
  const auto queued = active;
  const crypto::client_grant_t other {PERM::_all};
  assert(pending.may_stream());
  assert(active.allows_stream_action(PERM::clipboard_set));
  device.revoke();
  device = crypto::client_grant_t {PERM::_all};
  assert(!pending.may_stream());
  assert(!active.allows_stream_action(PERM::clipboard_set));
  assert(!queued.allows_stream_action(PERM::server_cmd));
  assert(other.may_stream() && device.may_stream());
  assert(!crypto::client_grant_t {}.may_stream());

  static_assert(static_cast<uint32_t>(PERM::_default) == 0x03000000);
  static_assert(static_cast<uint32_t>(PERM::_all) == 0x071F1F00);
  static_assert(static_cast<uint32_t>(PERM::_full_access) == 0x04131F00);
  constexpr auto without_controller = static_cast<PERM>(0x04131E00);
  static_assert(!crypto::grant_confirmed(without_controller, PERM::_full_access, false));
#if defined(_WIN32) && !defined(SOLTSTLAN_ENABLE_VIGEM)
  static_assert(!crypto::grant_confirmed(PERM::_default, without_controller, false));
  static_assert(crypto::grant_confirmed(PERM::_default, without_controller, true));
  static_assert(crypto::grant_confirmed(PERM::_all, without_controller, false));
#else
  static_assert(crypto::grant_confirmed(PERM::_default, without_controller, false));
#endif
  assert(!crypto::grant_confirmed(PERM::_default, PERM::_full_access, false));
  assert(!crypto::grant_confirmed(PERM::_default, PERM::_all, false));
  assert(crypto::grant_confirmed(PERM::_default, PERM::_all, true));
  assert(crypto::grant_confirmed(PERM::_all, PERM::_no, false));
}
