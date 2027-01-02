/**
 * @file src/platform/windows/dpi_scale.h
 * @brief Windows per-monitor DPI scaling application, persistence and recovery.
 */
#pragma once

// standard includes
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// local includes
#include "dpi_scale_policy.h"

namespace platf::dpi_scale {
  /**
   * @brief Initialize DPI persistence and attempt to recover any stale saved DPI state.
   * @param persistence_filepath Path to the persistent DPI state file inside the host config directory.
   */
  void init(const std::filesystem::path &persistence_filepath);

  /**
   * @brief Apply a Windows DPI percentage to the target active display (or primary display when empty).
   *
   * Saves the original DPI once per active override so `revert()` can restore it after streaming ends
   * or after an unexpected host crash/restart.
   *
   * @param target_display_or_id Display device ID (from libdisplaydevice) or GDI display name (`\\.\DISPLAY1`), or empty for primary.
   * @param requested_percent Desired DPI percentage (`100..500`); `0` is a no-op.
   * @param persist Whether to persist the original DPI to disk for crash recovery (false for ephemeral virtual displays).
   * @return `true` when the requested (or clamped) DPI is active on the display.
   */
  bool apply(const std::string &target_display_or_id, int requested_percent, bool persist = true);

  /**
   * @brief Restore any previously saved DPI override when the saved display is active and a user session is present.
   * @return `true` when no override remains pending (either nothing saved or restoration succeeded).
   */
  bool revert();

  /**
   * @brief Discard any saved DPI recovery state without changing the current display scaling.
   */
  void reset_persistence();

  /**
   * @brief Best-effort restore during host shutdown.
   */
  void shutdown();

#ifdef SUNSHINE_TESTS
  namespace testing {
    struct mock_display_t {
      std::string device_id;
      std::string gdi_name;
      bool primary {false};
    };

    struct backend_t {
      std::function<std::vector<mock_display_t>()> enumerate;
      std::function<std::optional<dpi_scale_range_t>(const std::string &device_id)> get_range;
      std::function<bool(const std::string &device_id, std::int32_t scale_rel)> set_rel;
    };

    void set_backend(backend_t backend);
    void reset_state();
  }  // namespace testing
#endif
}  // namespace platf::dpi_scale
