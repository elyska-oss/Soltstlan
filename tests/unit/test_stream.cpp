/**
 * @file tests/unit/test_stream.cpp
 * @brief Test src/stream.*
 */

#include <cstdint>
#include <functional>
#include <src/stream_packet_validation.h>
#include <string>
#include <vector>

namespace stream {
  std::vector<uint8_t> concat_and_insert(uint64_t insert_size, uint64_t slice_size, const std::string_view &data1, const std::string_view &data2);
}

#include "../tests_common.h"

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
