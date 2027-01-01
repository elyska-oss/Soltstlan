/**
 * @file tests/unit/test_utility.cpp
 * @brief Unit tests for src/utility.h.
 */
#include "../tests_common.h"

// standard includes
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

// local includes
#include <src/utility.h>

TEST(UtilityFromHexTests, ShortInputPadsUnusedBytesWithZeros) {
  EXPECT_EQ(util::from_hex<std::uint64_t>("ABCD"), util::endian::little(std::uint64_t {0xABCD}));
  EXPECT_EQ(util::from_hex<std::uint64_t>("ABCD", true), util::endian::big(std::uint64_t {0xABCD}));
}

TEST(UtilityFromHexTests, LongInputKeepsTheLowOrderBytes) {
  EXPECT_EQ(util::from_hex<std::uint32_t>("123456789A"), util::endian::little(std::uint32_t {0x3456789A}));
  EXPECT_EQ(util::from_hex<std::uint32_t>("123456789A", true), util::endian::big(std::uint32_t {0x3456789A}));
  EXPECT_EQ(util::from_hex<std::uint32_t>(std::string(64, 'F') + "01020304"), util::endian::little(std::uint32_t {0x01020304}));
}

TEST(UtilityFromHexTests, DecodesIntoAByteArrayWithoutPointerTypePunning) {
  const auto bytes = util::from_hex<std::array<std::uint8_t, 4>>("12:34:56:78", true);
  EXPECT_EQ(bytes, (std::array<std::uint8_t, 4> {0x12, 0x34, 0x56, 0x78}));
}

TEST(UtilityFromHexTests, DecodesMixedCaseNibblesAndHandlesEmptyInput) {
  const auto bytes = util::from_hex<std::array<std::byte, 6>>("0a:B1-cD.2e 3F 49", true);
  const std::array expected {
    std::byte {0x0A},
    std::byte {0xB1},
    std::byte {0xCD},
    std::byte {0x2E},
    std::byte {0x3F},
    std::byte {0x49},
  };
  EXPECT_EQ(bytes, expected);
  EXPECT_EQ(util::from_hex<std::uint32_t>(""), 0U);
}
