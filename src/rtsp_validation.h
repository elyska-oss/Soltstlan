/**
 * @file src/rtsp_validation.h
 * @brief Bounds checks for RTSP framing and stream negotiation.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rtsp_stream {
  constexpr std::string_view parse_setup_stream_type(std::string_view target) {
    const auto separator = target.find('=');
    if (separator == std::string_view::npos || separator + 1 == target.size()) {
      return {};
    }

    target.remove_prefix(separator + 1);
    return target.substr(0, target.find('/'));
  }

  constexpr bool encrypted_rtsp_payload_fits(std::size_t header_size, std::uint32_t payload_length, std::size_t remaining_capacity) {
    // Preserve the existing strict limit, leaving one byte free in the receive buffer.
    return header_size < remaining_capacity && payload_length < remaining_capacity - header_size;
  }

  constexpr std::size_t find_rtsp_header_end(std::string_view buffer, std::size_t previous_size) {
    // A delimiter split across reads can start up to three bytes before the new data.
    constexpr std::string_view delimiter = "\r\n\r\n";
    constexpr auto overlap = delimiter.size() - 1;
    const auto start = previous_size > overlap ? previous_size - overlap : 0;
    const auto pos = buffer.find(delimiter, start);
    return pos == std::string_view::npos ? pos : pos + delimiter.size();
  }

  constexpr std::size_t compute_warp_factor(int monitor_framerate, int session_fps) {
    if (monitor_framerate <= 0 || session_fps <= 0) {
      return 0;
    }

    // Session rates are in millihertz. Round positive ratios to the nearest integer.
    const auto monitor_millihertz = static_cast<std::uint64_t>(monitor_framerate) * 1000;
    const auto session_millihertz = static_cast<std::uint64_t>(session_fps);
    return static_cast<std::size_t>((monitor_millihertz + session_millihertz / 2) / session_millihertz);
  }
}  // namespace rtsp_stream
