/**
 * @file src/platform/windows/dpi_scale_policy.h
 * @brief Platform-independent validation and step-mapping policy for Windows per-monitor DPI scaling.
 */
#pragma once

// standard includes
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>

namespace platf::dpi_scale {
  /**
   * @brief Standard Windows per-monitor DPI scaling percentages supported by CCD relative DPI steps.
   */
  inline constexpr std::array<int, 12> STANDARD_DPI_SCALES {
    100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500
  };

  inline constexpr int CLIENT_DPI_FOLLOW_GLOBAL = -1;
  inline constexpr int DPI_SCALE_DISABLED = 0;

  /**
   * @brief Return whether a percentage is one of the standard Windows DPI scaling steps.
   */
  constexpr bool is_valid_dpi_scale(int percent) noexcept {
    for (const int step : STANDARD_DPI_SCALES) {
      if (step == percent) {
        return true;
      }
    }
    return false;
  }

  /**
   * @brief Sanitize the global `dd_dpi_scale` configuration value.
   *
   * Returns `0` (disabled) for unsupported values.
   */
  constexpr int sanitize_global_dpi_scale(int value) noexcept {
    if (value == DPI_SCALE_DISABLED || is_valid_dpi_scale(value)) {
      return value;
    }
    return DPI_SCALE_DISABLED;
  }

  /**
   * @brief Sanitize a per-client `dpi_scale` override.
   *
   * `-1` follows the global setting, `0` disables DPI changes for that client,
   * and standard Windows percentages (`100..500`) request that scaling level.
   */
  constexpr int sanitize_client_dpi_scale(int value) noexcept {
    if (value == CLIENT_DPI_FOLLOW_GLOBAL || value == DPI_SCALE_DISABLED || is_valid_dpi_scale(value)) {
      return value;
    }
    return CLIENT_DPI_FOLLOW_GLOBAL;
  }

  /**
   * @brief Resolve the effective DPI percentage for a streaming session (`0` = leave unchanged).
   * @param global_default Host global `dd_dpi_scale` (`0` or `100..500`).
   * @param client_override Per-client `dpi_scale` (`-1` = follow global, `0` = disabled, `100..500` = override).
   */
  constexpr int effective_dpi_scale(int global_default, int client_override) noexcept {
    const int sanitized_client = sanitize_client_dpi_scale(client_override);
    if (sanitized_client == DPI_SCALE_DISABLED) {
      return DPI_SCALE_DISABLED;
    }
    if (is_valid_dpi_scale(sanitized_client)) {
      return sanitized_client;
    }
    return sanitize_global_dpi_scale(global_default);
  }

  /**
   * @brief Relative DPI scaling bounds reported by Windows `DISPLAYCONFIG_DEVICE_INFO_GET_DPI_SCALE` (-3).
   */
  struct dpi_scale_range_t {
    std::int32_t min_rel {0};  ///< Minimum relative step from recommended (`<= 0`; `100%` is at `-min_rel` steps below recommended).
    std::int32_t cur_rel {0};  ///< Current relative step from recommended.
    std::int32_t max_rel {0};  ///< Maximum relative step from recommended (`>= 0`).
  };

  /**
   * @brief Resolved DPI transition plan clamped to the display's supported range.
   */
  struct dpi_scale_plan_t {
    int recommended_index {0};
    int current_percent {100};
    std::int32_t target_rel {0};
    int applied_percent {100};
    bool clamped {false};
  };

  /**
   * @brief Map a requested Windows DPI percentage onto the display's legal relative-step range.
   *
   * Returns `std::nullopt` if the driver-reported range is malformed or `requested_percent` is not valid.
   */
  constexpr std::optional<dpi_scale_plan_t> compute_dpi_scale_plan(const dpi_scale_range_t &range, int requested_percent) noexcept {
    if (!is_valid_dpi_scale(requested_percent)) {
      return std::nullopt;
    }
    if (range.min_rel > 0 || range.max_rel < 0) {
      return std::nullopt;
    }

    const std::int64_t recommended_index = -static_cast<std::int64_t>(range.min_rel);
    const std::int64_t max_index = recommended_index + static_cast<std::int64_t>(range.max_rel);
    const std::int64_t cur_index = recommended_index + static_cast<std::int64_t>(range.cur_rel);
    constexpr auto table_size = static_cast<std::int64_t>(STANDARD_DPI_SCALES.size());

    if (recommended_index < 0 || recommended_index >= table_size ||
        max_index < 0 || max_index >= table_size ||
        cur_index < 0 || cur_index > max_index) {
      return std::nullopt;
    }

    std::int64_t target_index = 0;
    int best_distance = 1000000;
    for (std::size_t i = 0; i <= static_cast<std::size_t>(max_index); ++i) {
      const int distance = std::abs(STANDARD_DPI_SCALES[i] - requested_percent);
      if (distance < best_distance) {
        best_distance = distance;
        target_index = static_cast<std::int64_t>(i);
      }
    }

    const int applied_percent = STANDARD_DPI_SCALES[static_cast<std::size_t>(target_index)];
    return dpi_scale_plan_t {
      .recommended_index = static_cast<int>(recommended_index),
      .current_percent = STANDARD_DPI_SCALES[static_cast<std::size_t>(cur_index)],
      .target_rel = static_cast<std::int32_t>(target_index - recommended_index),
      .applied_percent = applied_percent,
      .clamped = applied_percent != requested_percent,
    };
  }
}  // namespace platf::dpi_scale
