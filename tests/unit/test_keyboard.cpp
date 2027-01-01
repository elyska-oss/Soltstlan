/**
 * @file tests/unit/test_keyboard.cpp
 * @brief Unit tests for keyboard passthrough, extended modifiers and right-alt remapping.
 */
#include "../tests_common.h"

// standard includes
#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

// local includes
#include <src/config.h>
#include <src/input.h>

namespace {
  constexpr std::uint16_t VKEY_RETURN = 0x0D;
  constexpr std::uint16_t VKEY_MENU = 0x12;
  constexpr std::uint16_t VKEY_1 = 0x31;
  constexpr std::uint16_t VKEY_LWIN = 0x5B;
  constexpr std::uint16_t VKEY_LMENU = 0xA4;
  constexpr std::uint16_t VKEY_RMENU = 0xA5;

  class KeyboardPassthroughTest: public ::testing::Test {
  protected:
    void SetUp() override {
      original_input_ = config::input;
      config::input.keyboard = true;
      config::input.key_rightalt_to_key_win = false;
      config::input.keybindings.clear();
      config::input.key_repeat_delay = std::chrono::milliseconds {0};

      input::testing::reset_keyboard_state();
      events_.clear();
      input::testing::set_keyboard_sink([this](const input::testing::keyboard_event_t &event) {
        events_.push_back(event);
      });
      stream_input_ = input::alloc(std::make_shared<safe::mail_raw_t>());
      ASSERT_NE(stream_input_, nullptr);
    }

    void TearDown() override {
      input::testing::reset_keyboard_state();
      input::testing::set_keyboard_sink({});
      config::input = original_input_;
    }

    void press(std::uint16_t key_code, std::uint8_t modifiers = 0, std::uint8_t flags = 0) {
      input::testing::send_keyboard_packet(stream_input_, key_code, modifiers, flags, false);
    }

    void release(std::uint16_t key_code, std::uint8_t modifiers = 0, std::uint8_t flags = 0) {
      input::testing::send_keyboard_packet(stream_input_, key_code, modifiers, flags, true);
    }

    std::vector<input::testing::keyboard_event_t> taken_events() {
      auto result = std::move(events_);
      events_.clear();
      return result;
    }

    config::input_t original_input_ {};
    std::shared_ptr<input::input_t> stream_input_;
    std::vector<input::testing::keyboard_event_t> events_;
  };
}  // namespace

TEST_F(KeyboardPassthroughTest, PreservesExtendedEnterOnReleaseAndDisconnect) {
  press(VKEY_RETURN);
  release(VKEY_RETURN);
  auto events = taken_events();
  ASSERT_EQ(events.size(), 2U);
  EXPECT_EQ(events[0].key_code, VKEY_RETURN);
  EXPECT_FALSE(events[0].release);
  EXPECT_FALSE(events[0].extended);
  EXPECT_EQ(events[1].key_code, VKEY_RETURN);
  EXPECT_TRUE(events[1].release);
  EXPECT_FALSE(events[1].extended);

  press(VKEY_RETURN, MODIFIER_EXTENDED | MODIFIER_SHIFT);
  events = taken_events();
  ASSERT_EQ(events.size(), 3U);
  EXPECT_FALSE(events[0].extended);
  EXPECT_EQ(events[1].key_code, VKEY_RETURN);
  EXPECT_TRUE(events[1].extended);
  EXPECT_FALSE(events[2].extended);

  // The bit may be absent on key-up; release the key as it was pressed.
  release(VKEY_RETURN);
  events = taken_events();
  ASSERT_EQ(events.size(), 1U);
  EXPECT_EQ(events[0].key_code, VKEY_RETURN);
  EXPECT_TRUE(events[0].release);
  EXPECT_TRUE(events[0].extended);

  press(VKEY_RETURN, MODIFIER_EXTENDED);
  taken_events();
  input::testing::release_held_keys();
  events = taken_events();
  ASSERT_EQ(events.size(), 1U);
  EXPECT_EQ(events[0].key_code, VKEY_RETURN);
  EXPECT_TRUE(events[0].release);
  EXPECT_TRUE(events[0].extended);
}

TEST_F(KeyboardPassthroughTest, SuppressesSyntheticAltWhenRightAltIsRemappedToWin) {
  config::input.key_rightalt_to_key_win = true;
  config::input.keybindings.emplace(VKEY_RMENU, VKEY_LWIN);

  // Holding right-alt remaps to LWIN and must suppress synthetic ALT when the client still sets MODIFIER_ALT.
  press(VKEY_RMENU, MODIFIER_ALT);
  press(VKEY_1, MODIFIER_ALT);
  auto events = taken_events();
  ASSERT_EQ(events.size(), 2U);
  EXPECT_EQ(events[0].key_code, VKEY_LWIN);
  EXPECT_FALSE(events[0].release);
  EXPECT_EQ(events[1].key_code, VKEY_1);
  EXPECT_FALSE(events[1].release);

  release(VKEY_1, MODIFIER_ALT);
  release(VKEY_RMENU);
  taken_events();

  // After right-alt is released, a client MODIFIER_ALT without a held Alt key synthesizes VKEY_MENU normally.
  press(VKEY_1, MODIFIER_ALT);
  events = taken_events();
  ASSERT_EQ(events.size(), 3U);
  EXPECT_EQ(events[0].key_code, VKEY_MENU);
  EXPECT_FALSE(events[0].release);
  EXPECT_EQ(events[1].key_code, VKEY_1);
  EXPECT_EQ(events[2].key_code, VKEY_MENU);
  EXPECT_TRUE(events[2].release);

  release(VKEY_1);
  taken_events();

  // Real left-alt continues to emit VKEY_LMENU directly.
  press(VKEY_LMENU, MODIFIER_ALT);
  press(VKEY_1, MODIFIER_ALT);
  events = taken_events();
  ASSERT_EQ(events.size(), 2U);
  EXPECT_EQ(events[0].key_code, VKEY_LMENU);
  EXPECT_EQ(events[1].key_code, VKEY_1);
}

TEST_F(KeyboardPassthroughTest, ReleasesOriginalMappedKeyAndExtendedIdentityAfterKeybindingChange) {
  config::input.keybindings.emplace(VKEY_RETURN, VKEY_LWIN);
  press(VKEY_RETURN, MODIFIER_EXTENDED);
  auto events = taken_events();
  ASSERT_EQ(events.size(), 1U);
  EXPECT_EQ(events[0].key_code, VKEY_LWIN);
  EXPECT_TRUE(events[0].extended);

  // Even if keybindings change while held, releasing must emit the exact keycode and extended flag that went down.
  config::input.keybindings.clear();
  release(VKEY_RETURN);
  events = taken_events();
  ASSERT_EQ(events.size(), 1U);
  EXPECT_EQ(events[0].key_code, VKEY_LWIN);
  EXPECT_TRUE(events[0].release);
  EXPECT_TRUE(events[0].extended);
}
