// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/ring_size.hpp"

#include <gtest/gtest.h>

#include <expected>
#include <limits>
#include <numbers>

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-9;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();

// Checks that the factory refused, before reading the error: calling
// .error() on an expected that holds a value is undefined behaviour, and
// would let a factory that wrongly accepts its input pass the test.
void expect_rejected(const std::expected<UsRingSize, RingSizeError>& result,
                     RingSizeError expected_error) {
    ASSERT_FALSE(result.has_value()) << "accepted, as size " << result->number();
    EXPECT_EQ(result.error(), expected_error);
}

TEST(UsRingSize, SizeSevenHasKnownDiameter) {
    const auto size = UsRingSize::from_number(7.0);
    ASSERT_TRUE(size.has_value());
    EXPECT_NEAR(size->inner_diameter().value(), 17.3196, kTolerance);
}

TEST(UsRingSize, CircumferenceIsPiTimesDiameter) {
    const auto size = UsRingSize::from_number(6.5);
    ASSERT_TRUE(size.has_value());
    EXPECT_NEAR(size->inner_circumference().value(),
                std::numbers::pi * size->inner_diameter().value(), kTolerance);
}

TEST(UsRingSize, RangeLimitsAreInclusive) {
    EXPECT_TRUE(UsRingSize::from_number(UsRingSize::kMinSize).has_value());
    EXPECT_TRUE(UsRingSize::from_number(UsRingSize::kMaxSize).has_value());
}

TEST(UsRingSize, RejectsOutOfRange) {
    expect_rejected(UsRingSize::from_number(-0.25), RingSizeError::OutOfRange);
    expect_rejected(UsRingSize::from_number(16.25), RingSizeError::OutOfRange);
}

TEST(UsRingSize, RejectsNonFinite) {
    expect_rejected(UsRingSize::from_number(kNaN), RingSizeError::NotFinite);
    expect_rejected(UsRingSize::from_number(kInfinity), RingSizeError::NotFinite);
}

TEST(UsRingSize, RejectsDiameterOutsideTheScale) {
    // Size 0 is 11.63 mm and size 16 is 24.6348 mm.
    expect_rejected(UsRingSize::from_inner_diameter(Millimetres{11.0}), RingSizeError::OutOfRange);
    expect_rejected(UsRingSize::from_inner_diameter(Millimetres{25.0}), RingSizeError::OutOfRange);
}

TEST(UsRingSize, RejectsNonFiniteDiameter) {
    expect_rejected(UsRingSize::from_inner_diameter(Millimetres{kNaN}), RingSizeError::NotFinite);
    expect_rejected(UsRingSize::from_inner_diameter(Millimetres{kInfinity}),
                    RingSizeError::NotFinite);
}

TEST(UsRingSize, DiameterRoundTrip) {
    constexpr int kQuartersInRange = 64;  // sizes 0 to 16 in quarter steps
    for (int quarter = 0; quarter <= kQuartersInRange; ++quarter) {
        const double number = static_cast<double>(quarter) * 0.25;
        const auto size = UsRingSize::from_number(number);
        ASSERT_TRUE(size.has_value());
        const auto back = UsRingSize::from_inner_diameter(size->inner_diameter());
        ASSERT_TRUE(back.has_value()) << "size " << number;
        EXPECT_NEAR(back->number(), number, kTolerance);
    }
}

}  // namespace
}  // namespace lilivy::core
