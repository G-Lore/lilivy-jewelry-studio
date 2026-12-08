// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/colour.hpp"

#include <gtest/gtest.h>

namespace lilivy::core {
namespace {

// The brand's own tones (docs/brand/README.md), whose ratios that file gives
// to two decimals.
constexpr Rgb kPaper{.red = 0xFE, .green = 0xFC, .blue = 0xE7};
constexpr Rgb kPetal{.red = 0xF2, .green = 0xEC, .blue = 0xD0};
constexpr Rgb kLeaf{.red = 0x9A, .green = 0xAA, .blue = 0x65};
constexpr Rgb kInk{.red = 0x26, .green = 0x2D, .blue = 0x1C};
constexpr Rgb kNight{.red = 0x1E, .green = 0x24, .blue = 0x16};
constexpr Rgb kBlack{.red = 0, .green = 0, .blue = 0};
constexpr Rgb kWhite{.red = 255, .green = 255, .blue = 255};

// Half the last digit the brand README prints.
constexpr double kPrinted = 0.005;

TEST(ContrastRatio, ReproducesTheBrandReadme) {
    EXPECT_NEAR(contrast_ratio(kPetal, kNight), 13.41, kPrinted);
    EXPECT_NEAR(contrast_ratio(kLeaf, kNight), 6.30, kPrinted);
    EXPECT_NEAR(contrast_ratio(kInk, kPaper), 13.76, kPrinted);
}

TEST(ContrastRatio, RunsFromOneToTwentyOneInEitherOrder) {
    EXPECT_DOUBLE_EQ(contrast_ratio(kLeaf, kLeaf), 1.0);
    EXPECT_DOUBLE_EQ(contrast_ratio(kBlack, kWhite), 21.0);
    EXPECT_DOUBLE_EQ(contrast_ratio(kWhite, kBlack), 21.0);
    EXPECT_DOUBLE_EQ(contrast_ratio(kPetal, kNight), contrast_ratio(kNight, kPetal));
}

}  // namespace
}  // namespace lilivy::core
