/**
 * @file tests/unit/test_physical_outputs.cpp
 * @brief Offline mode selection policy for the single-output Windows path.
 */
#include <gtest/gtest.h>
#include <src/platform/windows/physical_outputs.h>

namespace {
  using physical_outputs::Mode;
  namespace policy = physical_outputs::detail;

  TEST(PhysicalOutputs, PreservesDesktopRefreshWhenSignalTimingDiffers) {
    EXPECT_FALSE(policy::use_signal_refresh(60000, 59951));
    EXPECT_FALSE(policy::use_signal_refresh(60000, 1000));
    EXPECT_FALSE(policy::use_signal_refresh(59940, 60000));
    EXPECT_TRUE(policy::use_signal_refresh(1000, 59940));
    EXPECT_TRUE(policy::use_signal_refresh(0, 60000));
    EXPECT_FALSE(policy::use_signal_refresh(1000, 0));
  }

  TEST(PhysicalOutputs, RefreshRoundTripsWithoutRoundingFractionalRequestsUp) {
    EXPECT_EQ(policy::millihertz(60000, 1001), 59940u);
    EXPECT_EQ(policy::millihertz(120000, 1001), 119880u);
    EXPECT_EQ(policy::millihertz(0, 0), 0u);
    EXPECT_EQ(policy::millihertz(UINT_MAX, 1), 0u);
    for (const unsigned value : {23976u, 29970u, 59940u, 59951u, 60000u, 119880u, 144000u, 240000u}) {
      const auto rate = policy::rate(value);
      EXPECT_EQ(policy::millihertz(rate.numerator, rate.denominator), value);
    }
    EXPECT_EQ(policy::rate(59940).denominator, 1001u);
    EXPECT_EQ(policy::rate(60000).denominator, 1u);
  }

  TEST(PhysicalOutputs, MissingPartsUseCurrentOrPreferredMode) {
    const Mode preferred {3840, 2160, 59940};
    EXPECT_EQ(policy::resolve({}, preferred), preferred);
    EXPECT_EQ(policy::resolve({1920, 1080, 0}, preferred), (Mode {1920, 1080, 59940}));
    EXPECT_EQ(policy::resolve({0, 0, 120000}, preferred), (Mode {3840, 2160, 120000}));
    EXPECT_EQ(policy::resolve({}, {}), Mode {});
  }

  TEST(PhysicalOutputs, OnlyAcceptsAnExactModeOrItsNtscCounterpart) {
    const Mode whole {1920, 1080, 60000};
    const Mode ntsc {1920, 1080, 59940};
    EXPECT_TRUE(policy::matches(whole, whole));
    EXPECT_TRUE(policy::matches(whole, ntsc));
    EXPECT_TRUE(policy::matches(ntsc, ntsc));
    EXPECT_FALSE(policy::matches(ntsc, whole));
    EXPECT_FALSE(policy::matches(whole, {1920, 1080, 59900}));
    EXPECT_FALSE(policy::matches(whole, {1280, 720, 59940}));
    EXPECT_FALSE(policy::matches({1920, 1080, 120000}, whole));
    EXPECT_FALSE(policy::matches({}, {}));
  }
}  // namespace
