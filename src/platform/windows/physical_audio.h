/**
 * @file src/platform/windows/physical_audio.h
 * @brief Preserve the Windows render defaults across a physical display change.
 */
#pragma once

namespace physical_audio {
  // Capture once before leaving the local desktop, including across reconnects.
  void remember();

  // Advisory only. WASAPI capture starts with the current console endpoint.
  [[nodiscard]] bool available();

  // Call after stream audio has stopped. False retains the snapshot for a retry
  // while HDMI is reconnecting. Success (including no audio) forgets it.
  [[nodiscard]] bool restore();

  // Abandon a pending restore without touching any Windows defaults.
  void clear();
}  // namespace physical_audio
