/**
 * @file tests/unit/test_input.cpp
 * @brief Unit tests for src/input.*.
 */
#include "../tests_common.h"

// standard includes
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <future>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

// moonlight-common-c includes
extern "C" {
#include <moonlight-common-c/src/Input.h>
}

// local includes
#include <src/config.h>
#include <src/input.h>
#include <src/input_mouse_sensitivity.h>
#include <src/permissions.h>
#include <src/utility.h>

namespace {
  std::vector<std::uint8_t> make_mouse_button_packet(std::uint8_t button, bool release) {
    NV_MOUSE_BUTTON_PACKET packet {};
    packet.header.size = util::endian::big<std::uint32_t>(sizeof(packet) - sizeof(packet.header.size));
    packet.header.magic = util::endian::little<std::uint32_t>(release ? MOUSE_BUTTON_UP_EVENT_MAGIC_GEN5 : MOUSE_BUTTON_DOWN_EVENT_MAGIC_GEN5);
    packet.button = button;

    std::vector<std::uint8_t> bytes(sizeof(packet));
    std::memcpy(bytes.data(), &packet, sizeof(packet));
    return bytes;
  }

  std::vector<std::uint8_t> make_rel_mouse_move_packet(std::int16_t delta_x, std::int16_t delta_y) {
    NV_REL_MOUSE_MOVE_PACKET packet {};
    packet.header.size = util::endian::big<std::uint32_t>(sizeof(packet) - sizeof(packet.header.size));
    packet.header.magic = util::endian::little<std::uint32_t>(MOUSE_MOVE_REL_MAGIC_GEN5);
    packet.deltaX = util::endian::big(delta_x);
    packet.deltaY = util::endian::big(delta_y);

    std::vector<std::uint8_t> bytes(sizeof(packet));
    std::memcpy(bytes.data(), &packet, sizeof(packet));
    return bytes;
  }

  class InputQueueAndMouseTest: public ::testing::Test {
  protected:
    void SetUp() override {
      original_input_ = config::input;
      config::input.mouse = true;
      config::input.keyboard = true;
      mouse_events_.clear();
      relative_mouse_events_.clear();
      input::testing::set_mouse_button_sink([this](const input::testing::mouse_button_event_t &event) {
        mouse_events_.push_back(event);
      });
      input::testing::set_relative_mouse_sink([this](const input::testing::relative_mouse_event_t &event) {
        relative_mouse_events_.push_back(event);
      });
    }

    void TearDown() override {
      input::testing::set_input_packet_hook({});
      input::testing::set_input_task_sink({});
      input::testing::release_held_mouse_buttons();
      input::testing::set_mouse_button_sink({});
      input::testing::set_relative_mouse_sink({});
      config::input = original_input_;
    }

    config::input_t original_input_ {};
    std::vector<input::testing::mouse_button_event_t> mouse_events_;
    std::vector<input::testing::relative_mouse_event_t> relative_mouse_events_;
  };
}  // namespace

TEST_F(InputQueueAndMouseTest, SerializesQueuedPacketsPerStreamAndAllowsIndependentStreams) {
  auto stream_input = input::alloc(std::make_shared<safe::mail_raw_t>());
  ASSERT_NE(stream_input, nullptr);

  std::vector<std::shared_ptr<input::input_t>> scheduled;
  input::testing::set_input_task_sink([&](std::shared_ptr<input::input_t> input) {
    scheduled.push_back(std::move(input));
  });

  const crypto::client_grant_t full_grant {crypto::PERM::_full_access};
  input::passthrough(stream_input, make_mouse_button_packet(BUTTON_MIDDLE, false), full_grant);
  ASSERT_EQ(scheduled.size(), 1U);
  EXPECT_EQ(scheduled.front(), stream_input);

  std::promise<void> first_started;
  std::promise<void> release_first;
  const auto release_signal = release_first.get_future().share();
  std::vector<std::uint32_t> dispatched_magics;
  input::testing::set_input_packet_hook([&](std::uint32_t magic) {
    dispatched_magics.push_back(magic);
    if (dispatched_magics.size() == 1U) {
      first_started.set_value();
      release_signal.wait();
    }
  });

  std::jthread worker {input::testing::process_queued_messages, stream_input};
  const auto started_status = first_started.get_future().wait_for(std::chrono::seconds {5});
  if (started_status != std::future_status::ready) {
    release_first.set_value();
    worker.join();
    FAIL() << "First queued packet did not reach the dispatch hook";
  }

  // Enqueuing a second packet for the same stream while the first is in flight
  // must not schedule a competing task.
  input::passthrough(stream_input, make_mouse_button_packet(BUTTON_MIDDLE, true), full_grant);
  EXPECT_EQ(scheduled.size(), 1U);
  EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 1U);

  // Another stream must still schedule its own independent worker task.
  auto other_input = input::alloc(std::make_shared<safe::mail_raw_t>());
  if (!other_input) {
    release_first.set_value();
    worker.join();
    FAIL() << "Could not allocate independent input stream";
  }
  input::passthrough(other_input, make_mouse_button_packet(BUTTON_RIGHT, false), full_grant);
  EXPECT_EQ(scheduled.size(), 2U);
  if (scheduled.size() == 2U) {
    EXPECT_EQ(scheduled.back(), other_input);
  }

  release_first.set_value();
  worker.join();
  input::testing::set_input_packet_hook({});
  input::testing::process_queued_messages(other_input);

  EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 0U);
  EXPECT_EQ(input::testing::queued_input_packet_count(other_input), 0U);
  ASSERT_EQ(dispatched_magics.size(), 2U);
  EXPECT_EQ(dispatched_magics[0], MOUSE_BUTTON_DOWN_EVENT_MAGIC_GEN5);
  EXPECT_EQ(dispatched_magics[1], MOUSE_BUTTON_UP_EVENT_MAGIC_GEN5);
  ASSERT_EQ(mouse_events_.size(), 3U);
  EXPECT_EQ(mouse_events_[0].button, BUTTON_MIDDLE);
  EXPECT_FALSE(mouse_events_[0].release);
  EXPECT_EQ(mouse_events_[1].button, BUTTON_MIDDLE);
  EXPECT_TRUE(mouse_events_[1].release);
  EXPECT_EQ(mouse_events_[2].button, BUTTON_RIGHT);
  EXPECT_FALSE(mouse_events_[2].release);
}

TEST_F(InputQueueAndMouseTest, YieldsAfterBoundedPacketBatch) {
  auto stream_input = input::alloc(std::make_shared<safe::mail_raw_t>());
  ASSERT_NE(stream_input, nullptr);

  std::vector<std::shared_ptr<input::input_t>> scheduled;
  input::testing::set_input_task_sink([&](std::shared_ptr<input::input_t> input) {
    scheduled.push_back(std::move(input));
  });

  const crypto::client_grant_t full_grant {crypto::PERM::_full_access};
  constexpr std::size_t packet_count = 33;
  for (std::size_t n = 0; n < packet_count; ++n) {
    input::passthrough(stream_input, make_mouse_button_packet(BUTTON_MIDDLE, (n % 2U) != 0U), full_grant);
  }
  ASSERT_EQ(scheduled.size(), 1U);

  input::testing::process_queued_messages(scheduled.front());
  EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 1U);
  ASSERT_EQ(scheduled.size(), 2U);

  input::testing::process_queued_messages(scheduled.back());
  EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 0U);
  EXPECT_EQ(scheduled.size(), 2U);
  EXPECT_EQ(mouse_events_.size(), packet_count);
}

TEST_F(InputQueueAndMouseTest, DropsQueuedPacketsWhenGrantIsRevoked) {
  auto stream_input = input::alloc(std::make_shared<safe::mail_raw_t>());
  ASSERT_NE(stream_input, nullptr);

  std::vector<std::shared_ptr<input::input_t>> scheduled;
  input::testing::set_input_task_sink([&](std::shared_ptr<input::input_t> input) {
    scheduled.push_back(std::move(input));
  });

  crypto::client_grant_t grant {crypto::PERM::_full_access};
  input::passthrough(stream_input, make_mouse_button_packet(BUTTON_MIDDLE, false), grant);
  ASSERT_EQ(scheduled.size(), 1U);

  grant.revoke();
  input::testing::process_queued_messages(scheduled.front());

  EXPECT_EQ(input::testing::queued_input_packet_count(stream_input), 0U);
  EXPECT_TRUE(mouse_events_.empty());
}

/**
 * @brief Verify the disconnect reset releases every held mouse button, including X2.
 */
TEST_F(InputQueueAndMouseTest, ReleasesEveryHeldMouseButtonOnDisconnect) {
  auto stream_input = input::alloc(std::make_shared<safe::mail_raw_t>());
  ASSERT_NE(stream_input, nullptr);

  const std::array<std::uint8_t, 5> buttons {{
    BUTTON_LEFT,
    BUTTON_MIDDLE,
    BUTTON_RIGHT,
    BUTTON_X1,
    BUTTON_X2,
  }};

  for (const auto button : buttons) {
    SCOPED_TRACE(static_cast<int>(button));
    mouse_events_.clear();

    input::testing::send_mouse_button_packet(stream_input, button, false);
    ASSERT_EQ(mouse_events_.size(), 1U);
    EXPECT_EQ(mouse_events_.back().button, button);
    EXPECT_FALSE(mouse_events_.back().release);

    // A disconnect must release the button even though the client never sent the release.
    input::testing::release_held_mouse_buttons();
    ASSERT_EQ(mouse_events_.size(), 2U);
    EXPECT_EQ(mouse_events_.back().button, button);
    EXPECT_TRUE(mouse_events_.back().release);
  }
}

TEST_F(InputQueueAndMouseTest, RetargetsRelativeMouseFromLatestStreamGeometry) {
  auto session_mail = std::make_shared<safe::mail_raw_t>();
  auto stream_input = input::alloc(session_mail);
  ASSERT_NE(stream_input, nullptr);

  // Before stream geometry arrives, relative movement falls back to untargeted deltas.
  input::testing::send_relative_mouse_packet(stream_input, 3, -2);
  ASSERT_EQ(relative_mouse_events_.size(), 1U);
  EXPECT_FALSE(relative_mouse_events_.back().touch_port.has_value());
  EXPECT_EQ(relative_mouse_events_.back().delta_x, 3);
  EXPECT_EQ(relative_mouse_events_.back().delta_y, -2);

  input::touch_port_t left_viewport {
    {
      .offset_x = -1920,
      .offset_y = 0,
      .width = 1920,
      .height = 1080,
      .env_offset_x = -1920,
      .env_offset_y = 0,
    },
    3840,
    1080,
    0.0F,
    0.0F,
    1.0F,
  };

  session_mail->event<input::touch_port_t>(mail::touch_port)->raise(left_viewport);
  input::testing::send_relative_mouse_packet(stream_input, 12, -7);
  ASSERT_EQ(relative_mouse_events_.size(), 2U);
  ASSERT_TRUE(relative_mouse_events_.back().touch_port.has_value());
  EXPECT_EQ(relative_mouse_events_.back().delta_x, 12);
  EXPECT_EQ(relative_mouse_events_.back().delta_y, -7);
  EXPECT_EQ(relative_mouse_events_.back().touch_port->offset_x, -1920);
  EXPECT_EQ(relative_mouse_events_.back().touch_port->offset_y, 0);
  EXPECT_EQ(relative_mouse_events_.back().touch_port->width, 3840);
  EXPECT_EQ(relative_mouse_events_.back().touch_port->height, 1080);
  EXPECT_EQ(relative_mouse_events_.back().touch_port->env_offset_x, -1920);
  EXPECT_EQ(relative_mouse_events_.back().touch_port->env_offset_y, 0);

  left_viewport.offset_x = 0;
  session_mail->event<input::touch_port_t>(mail::touch_port)->raise(left_viewport);
  input::testing::send_relative_mouse_packet(stream_input, -5, 9);
  ASSERT_EQ(relative_mouse_events_.size(), 3U);
  ASSERT_TRUE(relative_mouse_events_.back().touch_port.has_value());
  EXPECT_EQ(relative_mouse_events_.back().delta_x, -5);
  EXPECT_EQ(relative_mouse_events_.back().delta_y, 9);
  EXPECT_EQ(relative_mouse_events_.back().touch_port->offset_x, 0);
  EXPECT_EQ(relative_mouse_events_.back().touch_port->env_offset_x, -1920);
}

TEST_F(InputQueueAndMouseTest, ScalesRelativeMouseWithFractionalAccumulationAndClientOverride) {
  config::input.mouse_sensitivity = 1.5;

  auto global_stream = input::alloc(std::make_shared<safe::mail_raw_t>());
  ASSERT_NE(global_stream, nullptr);

  // 1 * 1.5 = 1.5 -> emits 1, carries +0.5; second 1 * 1.5 + 0.5 = 2.0 -> emits 2.
  input::testing::send_relative_mouse_packet(global_stream, 1, -1);
  input::testing::send_relative_mouse_packet(global_stream, 1, -1);
  ASSERT_EQ(relative_mouse_events_.size(), 2U);
  EXPECT_EQ(relative_mouse_events_[0].delta_x, 1);
  EXPECT_EQ(relative_mouse_events_[0].delta_y, -1);
  EXPECT_EQ(relative_mouse_events_[1].delta_x, 2);
  EXPECT_EQ(relative_mouse_events_[1].delta_y, -2);

  // Per-client override replaces global sensitivity independently.
  relative_mouse_events_.clear();
  auto slow_client_stream = input::alloc(std::make_shared<safe::mail_raw_t>(), 0.5);
  ASSERT_NE(slow_client_stream, nullptr);

  // First +1 * 0.5 = 0.5 -> suppressed (no zero-delta OS event), remainder preserved.
  input::testing::send_relative_mouse_packet(slow_client_stream, 1, 0);
  EXPECT_TRUE(relative_mouse_events_.empty());

  // Second +1 * 0.5 + 0.5 = 1.0 -> emits +1 cleanly.
  input::testing::send_relative_mouse_packet(slow_client_stream, 1, 0);
  ASSERT_EQ(relative_mouse_events_.size(), 1U);
  EXPECT_EQ(relative_mouse_events_[0].delta_x, 1);
  EXPECT_EQ(relative_mouse_events_[0].delta_y, 0);

  // Direct unit coverage for sanitization, reset and clamping.
  EXPECT_DOUBLE_EQ(input::sanitize_global_mouse_sensitivity(std::numeric_limits<double>::quiet_NaN()), 1.0);
  EXPECT_DOUBLE_EQ(input::sanitize_global_mouse_sensitivity(0.01), 0.1);
  EXPECT_DOUBLE_EQ(input::sanitize_global_mouse_sensitivity(42.0), 10.0);
  EXPECT_DOUBLE_EQ(input::sanitize_client_mouse_sensitivity(0.0), 0.0);
  EXPECT_DOUBLE_EQ(input::sanitize_client_mouse_sensitivity(-3.0), 0.0);
  EXPECT_DOUBLE_EQ(input::effective_mouse_sensitivity(1.5, 0.0), 1.5);
  EXPECT_DOUBLE_EQ(input::effective_mouse_sensitivity(1.5, 2.5), 2.5);

  input::relative_mouse_scaler_t scaler;
  const auto clamped = scaler.scale(20000, -20000, 10.0);
  EXPECT_EQ(clamped.first, 32767);
  EXPECT_EQ(clamped.second, -32767);
  scaler.reset();
  const auto exact = scaler.scale(7, -9, 1.0);
  EXPECT_EQ(exact.first, 7);
  EXPECT_EQ(exact.second, -9);
}

TEST_F(InputQueueAndMouseTest, BatchedQueuedRelativeMousePreservesSubPixelRemainderAcrossClients) {
  config::input.mouse_sensitivity = 1.5;

  std::vector<std::shared_ptr<input::input_t>> scheduled;
  input::testing::set_input_task_sink([&](std::shared_ptr<input::input_t> input) {
    scheduled.push_back(std::move(input));
  });

  const crypto::client_grant_t full_grant {crypto::PERM::_full_access};
  auto global_client = input::alloc(std::make_shared<safe::mail_raw_t>(), 0.0);
  auto custom_client = input::alloc(std::make_shared<safe::mail_raw_t>(), 2.0);
  ASSERT_NE(global_client, nullptr);
  ASSERT_NE(custom_client, nullptr);

  // Queue three consecutive +1 packets at 1.5x: total emitted is +4 with +0.5 remainder carried.
  input::passthrough(global_client, make_rel_mouse_move_packet(1, 0), full_grant);
  input::passthrough(global_client, make_rel_mouse_move_packet(1, 0), full_grant);
  input::passthrough(global_client, make_rel_mouse_move_packet(1, 0), full_grant);
  input::testing::process_queued_messages(global_client);

  int total_x = 0;
  int total_y = 0;
  for (const auto &ev : relative_mouse_events_) {
    total_x += ev.delta_x;
    total_y += ev.delta_y;
  }
  EXPECT_EQ(total_x, 4);
  EXPECT_EQ(total_y, 0);

  // Next +1 packet adds the carried +0.5 remainder: 1 * 1.5 + 0.5 = 2.0 -> emits +2.
  const auto before_fourth = relative_mouse_events_.size();
  input::passthrough(global_client, make_rel_mouse_move_packet(1, 0), full_grant);
  input::testing::process_queued_messages(global_client);
  ASSERT_EQ(relative_mouse_events_.size(), before_fourth + 1U);
  EXPECT_EQ(relative_mouse_events_.back().delta_x, 2);

  // Changing global sensitivity dynamically updates the follow-global client, but not the overridden client.
  config::input.mouse_sensitivity = 0.5;
  relative_mouse_events_.clear();
  input::passthrough(global_client, make_rel_mouse_move_packet(4, -2), full_grant);
  input::passthrough(custom_client, make_rel_mouse_move_packet(4, -2), full_grant);
  input::testing::process_queued_messages(global_client);
  input::testing::process_queued_messages(custom_client);

  ASSERT_EQ(relative_mouse_events_.size(), 2U);
  EXPECT_EQ(relative_mouse_events_[0].delta_x, 2);
  EXPECT_EQ(relative_mouse_events_[0].delta_y, -1);
  EXPECT_EQ(relative_mouse_events_[1].delta_x, 8);
  EXPECT_EQ(relative_mouse_events_[1].delta_y, -4);
}
