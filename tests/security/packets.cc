// Isolated Moonlight input layouts and Sunshine extensions used by Artemis.
#include "src/input_validation.h"
#include <cassert>
#include <vector>

using crypto::client_grant_t;
using crypto::PERM;

template<class Packet>
void check_input(std::uint32_t magic, PERM required) {
  const client_grant_t full {PERM::_all};
  std::vector<std::uint8_t> packet(sizeof(Packet));
  NV_INPUT_HEADER header {std::byteswap(static_cast<std::uint32_t>(packet.size() - 4)), magic};
  std::memcpy(packet.data(), &header, sizeof(header));
  assert(input::validate_input_packet(packet, full));
  for (auto bit : {PERM::input_mouse, PERM::input_kbd, PERM::input_controller, PERM::input_touch,
                   PERM::input_pen, PERM::clipboard_read, PERM::clipboard_set, PERM::launch, PERM::_no}) {
    const client_grant_t client {static_cast<PERM>(static_cast<uint32_t>(PERM::view) | static_cast<uint32_t>(bit))};
    assert(input::validate_input_packet(packet, client) == (bit == required));
  }
  auto enrolled = client_grant_t {PERM::_all};
  const auto session = enrolled;
  enrolled.revoke();
  assert(!input::validate_input_packet(packet, session));
  for (std::size_t n = 0; n < packet.size(); ++n) {
    assert(!input::validate_input_packet(std::span(packet).first(n), full));
  }
  header.size = std::byteswap(static_cast<std::uint32_t>(packet.size() - 3));
  packet.push_back(0);
  std::memcpy(packet.data(), &header, sizeof(header));
  assert(!input::validate_input_packet(packet, full));
}

int main() {
  check_input<NV_KEYBOARD_PACKET>(KEY_DOWN_EVENT_MAGIC, PERM::input_kbd);
  check_input<NV_KEYBOARD_PACKET>(KEY_UP_EVENT_MAGIC, PERM::input_kbd);
  check_input<NV_UNICODE_PACKET>(UTF8_TEXT_EVENT_MAGIC, PERM::input_kbd);
  check_input<NV_REL_MOUSE_MOVE_PACKET>(MOUSE_MOVE_REL_MAGIC_GEN5, PERM::input_mouse);
  check_input<NV_ABS_MOUSE_MOVE_PACKET>(MOUSE_MOVE_ABS_MAGIC, PERM::input_mouse);
  check_input<NV_MOUSE_BUTTON_PACKET>(MOUSE_BUTTON_DOWN_EVENT_MAGIC_GEN5, PERM::input_mouse);
  check_input<NV_MOUSE_BUTTON_PACKET>(MOUSE_BUTTON_UP_EVENT_MAGIC_GEN5, PERM::input_mouse);
  check_input<NV_SCROLL_PACKET>(SCROLL_MAGIC_GEN5, PERM::input_mouse);
  check_input<SS_HSCROLL_PACKET>(SS_HSCROLL_MAGIC, PERM::input_mouse);
  check_input<NV_MULTI_CONTROLLER_PACKET>(MULTI_CONTROLLER_MAGIC_GEN5, PERM::input_controller);
  check_input<SS_CONTROLLER_ARRIVAL_PACKET>(SS_CONTROLLER_ARRIVAL_MAGIC, PERM::input_controller);
  check_input<SS_CONTROLLER_TOUCH_PACKET>(SS_CONTROLLER_TOUCH_MAGIC, PERM::input_controller);
  check_input<SS_CONTROLLER_MOTION_PACKET>(SS_CONTROLLER_MOTION_MAGIC, PERM::input_controller);
  check_input<SS_CONTROLLER_BATTERY_PACKET>(SS_CONTROLLER_BATTERY_MAGIC, PERM::input_controller);
  check_input<SS_TOUCH_PACKET>(SS_TOUCH_MAGIC, PERM::input_touch);
  check_input<SS_PEN_PACKET>(SS_PEN_MAGIC, PERM::input_pen);
}
