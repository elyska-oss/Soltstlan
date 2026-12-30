// Standalone regression tests for the streaming protocol parsers.
#include "src/stream_packet_validation.h"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {
  void check_encrypted_control() {
    // Start at an odd address, immediately after the already-consumed packet type.
    alignas(8) std::array<std::uint8_t, 35> storage {0, 24, 0, 0x78, 0x56, 0x34, 0x12};
    auto payload = std::span {storage}.subspan(1);
    for (std::size_t size = 0; size < 26; ++size) {
      assert(!stream::parse_encrypted_control_packet(payload.first(size)));
    }

    const auto minimum = stream::parse_encrypted_control_packet(payload.first(26));
    assert(minimum && minimum->seq == 0x12345678);
    assert(minimum->tagged_cipher.data() == payload.data() + 6);
    assert(minimum->tagged_cipher.size() == 20);

    // Exercise every wire length, including 23, 24, exact, exact + 1 and 0xffff.
    for (std::size_t length = 0; length <= 0xffff; ++length) {
      payload[0] = static_cast<std::uint8_t>(length);
      payload[1] = static_cast<std::uint8_t>(length >> 8);
      const auto packet = stream::parse_encrypted_control_packet(payload);
      assert(packet.has_value() == (length >= 24 && length + 2 <= payload.size()));
      if (packet) {
        assert(packet->tagged_cipher.data() == payload.data() + 6);
        assert(packet->tagged_cipher.size() == length - 4);
      }
    }

    std::vector<std::uint8_t> maximum(0xffff + 2, 0xff);
    assert(!stream::parse_encrypted_control_packet(std::span {maximum}.first(maximum.size() - 1)));
    const auto packet = stream::parse_encrypted_control_packet(maximum);
    assert(packet && packet->seq == 0xffffffff && packet->tagged_cipher.size() == 0xffff - 4);
  }

  void check_decrypted_control() {
    const std::uint8_t bytes[] {0x06, 0x02, 2, 0, 0xaa, 0xbb};
    const std::span plaintext {bytes};
    for (std::size_t size = 0; size < 4; ++size) {
      assert(!stream::parse_decrypted_control_header(plaintext.first(size)));
    }
    const std::uint8_t header_only[] {0x06, 0x02, 0, 0};
    const auto empty = stream::parse_decrypted_control_header(header_only);
    assert(empty && empty->type == 0x0206 && empty->payload.empty());
    const auto header = stream::parse_decrypted_control_header(plaintext);
    assert(header && header->type == 0x0206);
    assert(header->payload.data() == bytes + 4 && header->payload.size() == 2);
  }

  void check_frame_reports() {
    alignas(8) const std::uint8_t bytes[] {0, 0x78, 0x56, 0x34, 0x12, 0xe8, 0x03, 0, 0, 0, 0, 0, 0, 0xfe, 0xff, 0xff, 0xff, 0xaa};
    const auto payload = std::span {bytes}.subspan(1);
    for (std::size_t size = 0; size < 16; ++size) {
      assert(!stream::parse_loss_stats(payload.first(size)));
      assert(!stream::parse_invalidate_ref_frames(payload.first(size)));
    }
    for (auto size : {16, 17}) {
      const auto stats = stream::parse_loss_stats(payload.first(size));
      assert(stats && stats->count == 0x12345678 && stats->t == 1000 && stats->lastGoodFrame == -2);
      const auto frames = stream::parse_invalidate_ref_frames(payload.first(size));
      assert(frames && frames->firstFrame == 0x000003e812345678LL && frames->lastFrame == -0x200000000LL);
    }
  }

  void check_legacy_input() {
    alignas(8) std::array<std::uint8_t, 39> storage {0, 0, 0, 0, 16};
    auto payload = std::span {storage}.subspan(1);
    for (std::size_t size = 0; size < 20; ++size) {
      assert(!stream::parse_legacy_input_data(payload.first(size)));
    }
    const auto tag = stream::parse_legacy_input_data(payload.first(20));
    assert(tag && tag->data() == payload.data() + 4 && tag->size() == 16);

    for (auto length : {0u, 15u, 35u, 0x10000000u, 0x7fffffffu, 0x80000000u, 0xffffffffu}) {
      for (std::size_t i = 0; i < 4; ++i) {
        payload[i] = static_cast<std::uint8_t>(length >> (24 - 8 * i));
      }
      assert(!stream::parse_legacy_input_data(payload));
    }

    // Trailing bytes must never contribute to the next input IV.
    payload[0] = payload[1] = payload[2] = 0;
    payload[3] = 32;
    payload[20] = 0x12;
    payload[35] = 0x34;
    payload[36] = payload[37] = 0xff;
    assert(!stream::parse_legacy_input_data(payload.first(35)));
    const auto cipher = stream::parse_legacy_input_data(payload);
    assert(cipher && cipher->size() == 32 && cipher->data() == payload.data() + 4);
    const auto iv = cipher->last<16>();
    assert(iv.front() == 0x12 && iv.back() == 0x34);
  }
}  // namespace

int main() {
  check_encrypted_control();
  check_decrypted_control();
  check_frame_reports();
  check_legacy_input();
}
