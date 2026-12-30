/**
 * @file src/windows_privilege_policy.h
 * @brief Local authorization for silent command elevation.
 */
#pragma once

namespace windows_privilege_policy {
  [[nodiscard]] constexpr bool may_request_linked_token(bool requested_elevated, bool allow_elevated_commands) noexcept {
    return requested_elevated && allow_elevated_commands;
  }
}  // namespace windows_privilege_policy
