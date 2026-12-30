/**
 * @file src/stream_packet_validation.h
 * @brief Bounds-checked views of incoming control packets.
 */
#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

namespace stream {
  using control_payload_t = std::span<const std::uint8_t>;

  namespace detail {
    template<typename T, std::endian order = std::endian::little>
    T read_control_field(std::span<const std::uint8_t, sizeof(T)> bytes) {
      T value;
      std::memcpy(&value, bytes.data(), sizeof(value));
      if constexpr (order != std::endian::native) {
        return std::byteswap(value);
      }
      return value;
    }
  }  // namespace detail

  struct encrypted_control_packet_t {
    std::uint32_t seq;
    control_payload_t tagged_cipher;
  };

  inline std::optional<encrypted_control_packet_t> parse_encrypted_control_packet(control_payload_t payload) {
    // Dispatch already consumed encryptedHeaderType. Only length and seq remain before the tag.
    if (payload.size() < 6) {
      return std::nullopt;
    }

    const auto length = detail::read_control_field<std::uint16_t>(payload.first<2>());
    // The declared length includes seq, the GCM tag and the encrypted v2 control header.
    if (length < 4 + 16 + 4 || static_cast<std::size_t>(length - 4) > payload.size() - 6) {
      return std::nullopt;
    }

    const auto seq = detail::read_control_field<std::uint32_t>(payload.subspan<2, 4>());
    return encrypted_control_packet_t {seq, payload.subspan(6, length - 4)};
  }

  struct decrypted_control_header_t {
    std::uint16_t type;
    control_payload_t payload;
  };

  inline std::optional<decrypted_control_header_t> parse_decrypted_control_header(control_payload_t plaintext) {
    if (plaintext.size() < 4) {
      return std::nullopt;
    }

    const auto type = detail::read_control_field<std::uint16_t>(plaintext.first<2>());
    return decrypted_control_header_t {type, plaintext.subspan(4)};
  }

  struct loss_stats_t {
    std::int32_t count;
    std::int32_t t;
    std::int32_t lastGoodFrame;
  };

  inline std::optional<loss_stats_t> parse_loss_stats(control_payload_t payload) {
    if (payload.size() < 4 * sizeof(std::int32_t)) {
      return std::nullopt;
    }

    return loss_stats_t {
      detail::read_control_field<std::int32_t>(payload.first<4>()),
      detail::read_control_field<std::int32_t>(payload.subspan<4, 4>()),
      detail::read_control_field<std::int32_t>(payload.subspan<12, 4>())
    };
  }

  struct invalidate_ref_frames_t {
    std::int64_t firstFrame;
    std::int64_t lastFrame;
  };

  inline std::optional<invalidate_ref_frames_t> parse_invalidate_ref_frames(control_payload_t payload) {
    if (payload.size() < 2 * sizeof(std::int64_t)) {
      return std::nullopt;
    }

    return invalidate_ref_frames_t {
      detail::read_control_field<std::int64_t>(payload.first<8>()),
      detail::read_control_field<std::int64_t>(payload.subspan<8, 8>())
    };
  }

  inline std::optional<control_payload_t> parse_legacy_input_data(control_payload_t payload) {
    if (payload.size() < 4) {
      return std::nullopt;
    }

    const auto length = detail::read_control_field<std::int32_t, std::endian::big>(payload.first<4>());
    if (length < 16 || static_cast<std::size_t>(length) > payload.size() - 4) {
      return std::nullopt;
    }

    return payload.subspan(4, static_cast<std::size_t>(length));
  }
}  // namespace stream
