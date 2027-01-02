/**
 * @file tests/unit/test_dpi_scale.cpp
 * @brief Unit tests for Windows DPI scaling policy and relative step planning.
 */
#include <gtest/gtest.h>

#include <src/platform/windows/dpi_scale_policy.h>

namespace {
  using namespace platf::dpi_scale;

  TEST(DpiScalePolicy, ValidatesStandardWindowsScaleStepsAndSanitizesOverrides) {
    for (const int step : STANDARD_DPI_SCALES) {
      EXPECT_TRUE(is_valid_dpi_scale(step)) << step;
      EXPECT_EQ(sanitize_global_dpi_scale(step), step);
      EXPECT_EQ(sanitize_client_dpi_scale(step), step);
    }

    for (const int invalid : {-2, -1, 0, 50, 99, 110, 133, 275, 501, 600}) {
      EXPECT_FALSE(is_valid_dpi_scale(invalid)) << invalid;
    }

    EXPECT_EQ(sanitize_global_dpi_scale(-1), DPI_SCALE_DISABLED);
    EXPECT_EQ(sanitize_global_dpi_scale(0), DPI_SCALE_DISABLED);
    EXPECT_EQ(sanitize_global_dpi_scale(137), DPI_SCALE_DISABLED);

    EXPECT_EQ(sanitize_client_dpi_scale(-1), CLIENT_DPI_FOLLOW_GLOBAL);
    EXPECT_EQ(sanitize_client_dpi_scale(0), DPI_SCALE_DISABLED);
    EXPECT_EQ(sanitize_client_dpi_scale(137), CLIENT_DPI_FOLLOW_GLOBAL);
  }

  TEST(DpiScalePolicy, ResolvesPerClientOverrideIndependentlyOfGlobalSetting) {
    // Follow global when client is -1.
    EXPECT_EQ(effective_dpi_scale(200, CLIENT_DPI_FOLLOW_GLOBAL), 200);
    EXPECT_EQ(effective_dpi_scale(0, CLIENT_DPI_FOLLOW_GLOBAL), 0);

    // Explicit client disable (0) suppresses non-zero global setting.
    EXPECT_EQ(effective_dpi_scale(200, DPI_SCALE_DISABLED), 0);

    // Explicit client override (e.g. iPad 300%) overrides both disabled and configured globals.
    EXPECT_EQ(effective_dpi_scale(0, 300), 300);
    EXPECT_EQ(effective_dpi_scale(150, 300), 300);

    // Invalid inputs fall back safely.
    EXPECT_EQ(effective_dpi_scale(137, CLIENT_DPI_FOLLOW_GLOBAL), 0);
    EXPECT_EQ(effective_dpi_scale(150, 137), 150);
  }

  TEST(DpiScalePolicy, ComputesRelativeStepsAndClampsToDriverReportedBounds) {
    // Recommended 150% (index 2 => min_rel = -2), current 150% (cur_rel = 0), max 250% (index 6 => max_rel = 4).
    const dpi_scale_range_t display_4k {.min_rel = -2, .cur_rel = 0, .max_rel = 4};

    const auto to_200 = compute_dpi_scale_plan(display_4k, 200);
    ASSERT_TRUE(to_200.has_value());
    EXPECT_EQ(to_200->current_percent, 150);
    EXPECT_EQ(to_200->applied_percent, 200);
    EXPECT_EQ(to_200->target_rel, 2);
    EXPECT_FALSE(to_200->clamped);

    // Requesting 300% on a display capped at 250% clamps cleanly to max_rel = 4 (250%).
    const auto to_300 = compute_dpi_scale_plan(display_4k, 300);
    ASSERT_TRUE(to_300.has_value());
    EXPECT_EQ(to_300->current_percent, 150);
    EXPECT_EQ(to_300->applied_percent, 250);
    EXPECT_EQ(to_300->target_rel, 4);
    EXPECT_TRUE(to_300->clamped);

    // Restoring back to 100% reaches min_rel = -2 cleanly without clamping.
    const dpi_scale_range_t currently_200 {.min_rel = -2, .cur_rel = 2, .max_rel = 4};
    const auto to_100 = compute_dpi_scale_plan(currently_200, 100);
    ASSERT_TRUE(to_100.has_value());
    EXPECT_EQ(to_100->current_percent, 200);
    EXPECT_EQ(to_100->applied_percent, 100);
    EXPECT_EQ(to_100->target_rel, -2);
    EXPECT_FALSE(to_100->clamped);

    // Recommended 100% (min_rel = 0) up to 350% (max_rel = 8).
    const dpi_scale_range_t display_5k {.min_rel = 0, .cur_rel = 4, .max_rel = 8};
    const auto ipad_300 = compute_dpi_scale_plan(display_5k, 300);
    ASSERT_TRUE(ipad_300.has_value());
    EXPECT_EQ(ipad_300->current_percent, 200);
    EXPECT_EQ(ipad_300->applied_percent, 300);
    EXPECT_EQ(ipad_300->target_rel, 7);
    EXPECT_FALSE(ipad_300->clamped);
  }

  TEST(DpiScalePolicy, RejectsMalformedDriverRangesAndInvalidRequests) {
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = 1, .cur_rel = 1, .max_rel = 3}, 150).has_value());
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = -2, .cur_rel = 0, .max_rel = -3}, 150).has_value());
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = -2, .cur_rel = 5, .max_rel = 4}, 150).has_value());
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = -20, .cur_rel = 0, .max_rel = 2}, 150).has_value());
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = -2, .cur_rel = 0, .max_rel = 4}, 137).has_value());
    EXPECT_FALSE(compute_dpi_scale_plan({.min_rel = -2, .cur_rel = 0, .max_rel = 4}, 0).has_value());
  }
}  // namespace
