/**
 * @file src/input_mouse_sensitivity.h
 * @brief Validation and sub-pixel scaling helpers for relative mouse sensitivity.
 */
#pragma once

// standard includes
#include <algorithm>
#include <cmath>
#include <utility>

namespace input {
  constexpr double MIN_MOUSE_SENSITIVITY = 0.1;
  constexpr double MAX_MOUSE_SENSITIVITY = 10.0;
  constexpr double DEFAULT_MOUSE_SENSITIVITY = 1.0;
  constexpr double CLIENT_MOUSE_SENSITIVITY_FOLLOW_GLOBAL = 0.0;

  /**
   * @brief Clamp a global relative mouse sensitivity multiplier to the supported range.
   *
   * Invalid, NaN, infinite, or non-positive values fall back to `1.0`.
   */
  constexpr double sanitize_global_mouse_sensitivity(double value) noexcept {
    if (!std::isfinite(value) || value <= 0.0) {
      return DEFAULT_MOUSE_SENSITIVITY;
    }
    return std::clamp(value, MIN_MOUSE_SENSITIVITY, MAX_MOUSE_SENSITIVITY);
  }

  /**
   * @brief Sanitize a per-client relative mouse sensitivity override.
   *
   * Zero or non-positive/non-finite values mean "follow the global host setting".
   */
  constexpr double sanitize_client_mouse_sensitivity(double value) noexcept {
    if (!std::isfinite(value) || value <= 0.0) {
      return CLIENT_MOUSE_SENSITIVITY_FOLLOW_GLOBAL;
    }
    return std::clamp(value, MIN_MOUSE_SENSITIVITY, MAX_MOUSE_SENSITIVITY);
  }

  /**
   * @brief Resolve the effective relative mouse sensitivity for a streaming session.
   * @param global_default Host global multiplier (`0.1..10.0`).
   * @param client_override Per-client multiplier (`0.0` = follow global, `0.1..10.0` = override).
   */
  constexpr double effective_mouse_sensitivity(double global_default, double client_override) noexcept {
    const double sanitized_client = sanitize_client_mouse_sensitivity(client_override);
    if (sanitized_client > 0.0) {
      return sanitized_client;
    }
    return sanitize_global_mouse_sensitivity(global_default);
  }

  /**
   * @brief Accumulates fractional pixel deltas when scaling relative mouse movement.
   *
   * Preserves slow sub-pixel motion without dropping counts or overflowing `int`.
   */
  struct relative_mouse_scaler_t {
    static constexpr double MAX_EMIT_DELTA = 32767.0;

    double remainder_x {0.0};
    double remainder_y {0.0};

    void reset() noexcept {
      remainder_x = 0.0;
      remainder_y = 0.0;
    }

    std::pair<int, int> scale(int delta_x, int delta_y, double sensitivity) noexcept {
      const double factor = sanitize_global_mouse_sensitivity(sensitivity);
      if (factor == DEFAULT_MOUSE_SENSITIVITY) {
        reset();
        return {delta_x, delta_y};
      }

      const double raw_x = static_cast<double>(delta_x) * factor + remainder_x;
      const double raw_y = static_cast<double>(delta_y) * factor + remainder_y;
      const double clamped_x = std::clamp(raw_x, -MAX_EMIT_DELTA, MAX_EMIT_DELTA);
      const double clamped_y = std::clamp(raw_y, -MAX_EMIT_DELTA, MAX_EMIT_DELTA);

      const int out_x = static_cast<int>(std::trunc(clamped_x));
      const int out_y = static_cast<int>(std::trunc(clamped_y));

      remainder_x = clamped_x - static_cast<double>(out_x);
      remainder_y = clamped_y - static_cast<double>(out_y);

      return {out_x, out_y};
    }
  };
}  // namespace input
