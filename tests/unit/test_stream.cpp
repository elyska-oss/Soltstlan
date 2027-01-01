/**
 * @file tests/unit/test_stream.cpp
 * @brief Test src/stream.*
 */

#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <src/config.h>
#include <src/stream_packet_validation.h>
#include <src/utility.h>
#include <string>
#include <utility>
#include <vector>

namespace stream {
  std::vector<uint8_t> concat_and_insert(uint64_t insert_size, uint64_t slice_size, const std::string_view &data1, const std::string_view &data2);
  bool test_receive_ping_endpoints(bool session_id_pings);
  std::optional<std::pair<std::uint32_t, std::uint32_t>> test_accepted_peer_timeout();
}  // namespace stream

#include "../tests_common.h"

TEST(StreamPingTests, KeepsLegacyAudioAndVideoSenderEndpointsSeparate) {
  for (int attempt = 0; attempt < 20; ++attempt) {
    ASSERT_TRUE(stream::test_receive_ping_endpoints(false)) << "Attempt " << attempt;
  }
}

TEST(StreamPingTests, KeepsSessionIdAudioAndVideoSenderEndpointsSeparate) {
  for (int attempt = 0; attempt < 20; ++attempt) {
    ASSERT_TRUE(stream::test_receive_ping_endpoints(true)) << "Attempt " << attempt;
  }
}

/**
 * @brief The accepted control peer's ENet retry window is extended to ping_timeout but never shortened below
 * ENet's default minimum and maximum.
 */
TEST(StreamControlTests, ConfiguresPeerTimeoutOnConnect) {
  using namespace std::chrono_literals;
  const auto original = config::stream.ping_timeout;
  auto restore = util::fail_guard([original] {
    config::stream.ping_timeout = original;
  });

  struct expected_t {
    std::chrono::milliseconds ping_timeout;
    std::uint32_t minimum;
    std::uint32_t maximum;
  };

  for (const auto &[ping_timeout, minimum, maximum] : {
         expected_t {1000ms, 5000, 30000},
         expected_t {10000ms, 10000, 30000},
         expected_t {45000ms, 45000, 45000},
       }) {
    SCOPED_TRACE(ping_timeout.count());
    config::stream.ping_timeout = ping_timeout;
    const auto timeout = stream::test_accepted_peer_timeout();
    config::stream.ping_timeout = original;
    ASSERT_TRUE(timeout.has_value());
    EXPECT_EQ(timeout->first, minimum);
    EXPECT_EQ(timeout->second, maximum);
  }
}

TEST(ConcatAndInsertTests, ConcatNoInsertionTest) {
  char b1[] = {'a', 'b'};
  char b2[] = {'c', 'd', 'e'};
  auto res = stream::concat_and_insert(0, 2, std::string_view {b1, sizeof(b1)}, std::string_view {b2, sizeof(b2)});
  auto expected = std::vector<uint8_t> {'a', 'b', 'c', 'd', 'e'};
  ASSERT_EQ(res, expected);
}

TEST(ConcatAndInsertTests, ConcatLargeStrideTest) {
  char b1[] = {'a', 'b'};
  char b2[] = {'c', 'd', 'e'};
  auto res = stream::concat_and_insert(1, sizeof(b1) + sizeof(b2) + 1, std::string_view {b1, sizeof(b1)}, std::string_view {b2, sizeof(b2)});
  auto expected = std::vector<uint8_t> {0, 'a', 'b', 'c', 'd', 'e'};
  ASSERT_EQ(res, expected);
}

TEST(ConcatAndInsertTests, ConcatSmallStrideTest) {
  char b1[] = {'a', 'b'};
  char b2[] = {'c', 'd', 'e'};
  auto res = stream::concat_and_insert(1, 1, std::string_view {b1, sizeof(b1)}, std::string_view {b2, sizeof(b2)});
  auto expected = std::vector<uint8_t> {0, 'a', 0, 'b', 0, 'c', 0, 'd', 0, 'e'};
  ASSERT_EQ(res, expected);
}

TEST(VideoBatchSizingTests, EncryptedBatchesStayWithinUdpLimit) {
  // Unencrypted LAN (1392 + 16 = 1408)
  EXPECT_EQ(stream::video_send_batch_size(1408, 0), 46u);
  EXPECT_LE(stream::video_send_batch_size(1408, 0) * stream::video_wire_block_size(1408, 0), stream::MAX_UDP_BATCH_BYTES);
  EXPECT_EQ(stream::video_ratecontrol_packets_per_ms(1408, 0), 71u);

  // Encrypted LAN (1392 + 16 + 32 = 1440): 46 * 1440 = 66240 would exceed 64 KiB
  EXPECT_EQ(stream::video_send_batch_size(1408, 32), 45u);
  EXPECT_LE(stream::video_send_batch_size(1408, 32) * stream::video_wire_block_size(1408, 32), stream::MAX_UDP_BATCH_BYTES);
  EXPECT_EQ(stream::video_ratecontrol_packets_per_ms(1408, 32), 69u);

  // Encrypted WAN (1024 + 16 + 32 = 1072): 63 * 1072 = 67536 would exceed 64 KiB
  EXPECT_EQ(stream::video_send_batch_size(1040, 32), 61u);
  EXPECT_LE(stream::video_send_batch_size(1040, 32) * stream::video_wire_block_size(1040, 32), stream::MAX_UDP_BATCH_BYTES);

  // Small packets clamp to 64; zero/oversized packets stay >= 1
  EXPECT_EQ(stream::video_send_batch_size(512, 0), 64u);
  EXPECT_EQ(stream::video_send_batch_size(70000, 32), 1u);
  EXPECT_EQ(stream::video_send_batch_size(0, 0), 1u);
  EXPECT_EQ(stream::video_ratecontrol_packets_per_ms(0, 0), 1u);
}
