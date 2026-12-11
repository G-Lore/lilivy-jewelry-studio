// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/alloy.hpp"

#include <gtest/gtest.h>

#include <array>
#include <expected>
#include <string>
#include <string_view>
#include <variant>

#include "lilivy/core/role.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-9;

/// An alloy and the density its source states, copied from the source
/// itself (the table's comment names it), so that a slip in the table
/// fails here.
struct Sourced {
    Alloy alloy;
    std::string_view key;
    double density;
};

constexpr std::array kSourced{
    Sourced{.alloy = Alloy::Gold24k, .key = "24k", .density = 19.32},               // APMEX
    Sourced{.alloy = Alloy::Gold22kYellow, .key = "22k-yellow", .density = 17.80},  // Palloys
    Sourced{.alloy = Alloy::Gold18kYellow, .key = "18k-yellow", .density = 15.58},  // Stuller
    Sourced{.alloy = Alloy::Gold18kWhite, .key = "18k-white", .density = 14.64},    // Stuller
    Sourced{.alloy = Alloy::Gold18kRose, .key = "18k-rose", .density = 15.18},      // Stuller
    Sourced{.alloy = Alloy::Gold14kYellow, .key = "14k-yellow", .density = 13.07},  // Stuller
    Sourced{.alloy = Alloy::Gold14kWhite, .key = "14k-white", .density = 12.61},    // Stuller
    Sourced{.alloy = Alloy::Gold14kRose, .key = "14k-rose", .density = 13.26},      // Stuller
    Sourced{.alloy = Alloy::Gold10kYellow, .key = "10k-yellow", .density = 11.57},  // Stuller
    Sourced{.alloy = Alloy::Sterling925, .key = "sterling-925", .density = 10.40},  // Stuller
    Sourced{.alloy = Alloy::Platinum950, .key = "platinum-950", .density = 20.80},  // Stuller
    Sourced{
        .alloy = Alloy::Palladium950, .key = "palladium-950", .density = 11.84},  // Hoover & Strong
};

TEST(Alloy, EveryAlloyHasItsSourcedDensity) {
    ASSERT_EQ(kAlloys.size(), kSourced.size());
    for (const Sourced& sourced : kSourced) {
        SCOPED_TRACE(std::string{sourced.key});
        EXPECT_EQ(facts(sourced.alloy).alloy, sourced.alloy);
        EXPECT_EQ(facts(sourced.alloy).key, sourced.key);
        EXPECT_NEAR(facts(sourced.alloy).density, sourced.density, kTolerance);
    }
}

TEST(Alloy, FinenessIsPartsPerThousand) {
    EXPECT_EQ(facts(Alloy::Gold18kRose).fineness, 750U);
    EXPECT_EQ(facts(Alloy::Gold14kWhite).fineness, 585U);
    EXPECT_EQ(facts(Alloy::Sterling925).fineness, 925U);
    EXPECT_EQ(facts(Alloy::Platinum950).fineness, 950U);
    for (const AlloyFacts& each : kAlloys) {
        EXPECT_GT(each.fineness, 0U);
        EXPECT_LT(each.fineness, 1000U);
    }
}

// A cubic centimetre weighs the density in grams.
TEST(Alloy, OneCubicCentimetreWeighsItsDensity) {
    for (const AlloyFacts& each : kAlloys) {
        SCOPED_TRACE(std::string{each.key});
        EXPECT_NEAR(casting_weight(1000.0, each.alloy).value(), each.density, kTolerance);
    }
}

TEST(Alloy, WeightScalesWithVolume) {
    EXPECT_NEAR(casting_weight(0.0, Alloy::Gold18kYellow).value(), 0.0, kTolerance);
    EXPECT_NEAR(casting_weight(250.0, Alloy::Sterling925).value(), 2.6, kTolerance);
}

TEST(Alloy, ParsesEveryKey) {
    for (const AlloyFacts& each : kAlloys) {
        SCOPED_TRACE(std::string{each.key});
        const auto parsed = parse_alloy(each.key);
        ASSERT_TRUE(parsed.has_value());
        EXPECT_EQ(*parsed, each.alloy);
    }
}

TEST(Alloy, ParsesEitherCase) {
    const auto parsed = parse_alloy("18K-Yellow");
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(*parsed, Alloy::Gold18kYellow);
}

TEST(Alloy, RefusesAnUnknownName) {
    for (const std::string_view name : {"", "18k", "18k-green", "18k-yellow ", " 18k-yellow",
                                        "18k_yellow", "gold", "18k-yellowx"}) {
        SCOPED_TRACE(std::string{name});
        const auto parsed = parse_alloy(name);
        ASSERT_FALSE(parsed.has_value());
        EXPECT_EQ(parsed.error(), AlloyError::Unknown);
    }
}

TEST(Role, ComparesByAlloy) {
    const ObjectRole plain = Plain{};
    const ObjectRole gold = Metal{.alloy = Alloy::Gold18kYellow};
    EXPECT_EQ(plain, ObjectRole{Plain{}});
    EXPECT_EQ(gold, ObjectRole{Metal{.alloy = Alloy::Gold18kYellow}});
    EXPECT_NE(gold, ObjectRole{Metal{.alloy = Alloy::Gold18kWhite}});
    EXPECT_NE(gold, plain);
}

}  // namespace
}  // namespace lilivy::core
