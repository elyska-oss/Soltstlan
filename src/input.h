/**
 * @file src/input.h
 * @brief Declarations for gamepad, keyboard, and mouse input handling.
 */
#pragma once

// standard includes
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>

// local includes
#include "platform/common.h"
#include "thread_safe.h"
#include "crypto.h"

#ifndef MODIFIER_EXTENDED
  #define MODIFIER_EXTENDED 0x10
#endif

namespace input {
  struct input_t;

  void print(void *input);
  void reset(std::shared_ptr<input_t> &input);
  void passthrough(std::shared_ptr<input_t> &input, std::vector<std::uint8_t> &&input_data, const crypto::client_grant_t &grant);

  [[nodiscard]] std::unique_ptr<platf::deinit_t> init();
#ifdef _WIN32
  // Call after joining the sessions and before stopping the shared worker.
  void stop_dispatch();
#endif

  bool probe_gamepads();

  std::shared_ptr<input_t> alloc(safe::mail_t mail, double mouse_sensitivity = 0.0);

  struct touch_port_t: public platf::touch_port_t {
    int env_width, env_height;

    // Offset x and y coordinates of the client
    float client_offsetX, client_offsetY;

    float scalar_inv;

    explicit operator bool() const {
      return width != 0 && height != 0 && env_width != 0 && env_height != 0;
    }
  };

  /**
   * @brief Scale the ellipse axes according to the provided size.
   * @param val The major and minor axis pair.
   * @param rotation The rotation value from the touch/pen event.
   * @param scalar The scalar cartesian coordinate pair.
   * @return The major and minor axis pair.
   */
  std::pair<float, float> scale_client_contact_area(const std::pair<float, float> &val, uint16_t rotation, const std::pair<float, float> &scalar);

#ifdef SUNSHINE_TESTS
  namespace testing {
    /**
     * @brief Keyboard event emitted toward the platform backend.
     */
    struct keyboard_event_t {
      std::uint16_t key_code;  ///< Platform keycode after the configured keybinding remap.
      bool release;  ///< Whether the event releases the key.
      std::uint8_t flags;  ///< Bit flags carried by the client keyboard packet.
      bool extended = false;  ///< Whether the client positively identified an extended key.
    };

    /**
     * @brief Relative mouse event emitted toward the platform backend.
     */
    struct relative_mouse_event_t {
      std::optional<platf::touch_port_t> touch_port;  ///< Target desktop/display bounds when known.
      int delta_x;  ///< Horizontal delta.
      int delta_y;  ///< Vertical delta.
    };

    /**
     * @brief Mouse button event emitted toward the platform backend.
     */
    struct mouse_button_event_t {
      int button;  ///< Moonlight mouse button identifier.
      bool release;  ///< Whether the event releases the button.
    };

    /**
     * @brief Count queued input packets waiting for dispatch on a stream.
     * @param input Retained stream input state.
     * @return Number of packets currently queued.
     */
    std::size_t queued_input_packet_count(const std::shared_ptr<input_t> &input);

    /**
     * @brief Install a callback called just before dispatching a queued input packet in a test.
     * @param hook Callback receiving the packet magic, or empty to remove it.
     */
    void set_input_packet_hook(std::function<void(std::uint32_t)> hook);

    /**
     * @brief Redirect input task scheduling to a test callback.
     * @param sink Callback receiving the stream whose packet task was queued, or empty to restore the worker pool.
     */
    void set_input_task_sink(std::function<void(std::shared_ptr<input_t>)> sink);

    /**
     * @brief Process queued input packets on the calling thread in a test.
     * @param input Retained stream input state.
     */
    void process_queued_messages(std::shared_ptr<input_t> input);

    /**
     * @brief Redirect emitted keyboard events to a test callback.
     * @param sink Callback receiving emitted keyboard events, or empty to restore the platform backend.
     */
    void set_keyboard_sink(std::function<void(const keyboard_event_t &)> sink);

    /**
     * @brief Process one client keyboard packet on the calling thread.
     * @param input Retained input state.
     * @param key_code Client virtual-key code.
     * @param modifiers Client modifier bitmask (MODIFIER_*).
     * @param flags Client keyboard packet flags.
     * @param release Whether the packet releases the key.
     */
    void send_keyboard_packet(std::shared_ptr<input_t> &input, std::uint16_t key_code, std::uint8_t modifiers, std::uint8_t flags, bool release);

    /**
     * @brief Forget every key Sunshine tracks as pressed and cancel any pending key repeat.
     */
    void reset_keyboard_state();

    /**
     * @brief Release every key Sunshine tracks as pressed, as a disconnect does.
     */
    void release_held_keys();

    /**
     * @brief Redirect emitted relative mouse events to a test callback.
     * @param sink Callback receiving emitted relative mouse events, or empty to restore the platform backend.
     */
    void set_relative_mouse_sink(std::function<void(const relative_mouse_event_t &)> sink);

    /**
     * @brief Process one client relative-mouse packet on the calling thread.
     * @param input Retained input state.
     * @param delta_x Horizontal client mouse delta.
     * @param delta_y Vertical client mouse delta.
     */
    void send_relative_mouse_packet(std::shared_ptr<input_t> &input, std::int16_t delta_x, std::int16_t delta_y);

    /**
     * @brief Redirect emitted mouse button events to a test callback.
     * @param sink Callback receiving emitted mouse button events, or empty to restore the platform backend.
     */
    void set_mouse_button_sink(std::function<void(const mouse_button_event_t &)> sink);

    /**
     * @brief Process one client mouse button packet on the calling thread.
     * @param input Retained input state.
     * @param button Moonlight mouse button identifier, from BUTTON_LEFT through BUTTON_X2.
     * @param release Whether the packet releases the button.
     */
    void send_mouse_button_packet(std::shared_ptr<input_t> &input, std::uint8_t button, bool release);

    /**
     * @brief Release every mouse button Sunshine tracks as pressed, as a disconnect does.
     */
    void release_held_mouse_buttons();
  }  // namespace testing
#endif
}  // namespace input
