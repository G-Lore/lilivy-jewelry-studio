// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/gem_material.hpp"

#include <gtest/gtest.h>

#include <array>
#include <string>
#include <string_view>

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-9;

/// A material and what its sources print, copied from the sources
/// themselves (the table's comment names them), so that a slip in the
/// table fails here: the commonly quoted specific gravity the table keeps
/// and the IGS range it must lie in, the low end of the IGS (or, for moissanite, Nassau's)
/// refractive-index range, and the dispersion.
struct Sourced {
    GemMaterial material;
    std::string_view key;
    double specific_gravity;
    double gravity_low;
    double gravity_high;
    double refractive_index;
    double dispersion;
};

constexpr std::array kSourced{
    Sourced{GemMaterial::Diamond, "diamond", 3.52, 3.50, 3.53, 2.417, 0.044},
    Sourced{GemMaterial::Moissanite, "moissanite", 3.22, 3.10, 3.22, 2.648, 0.104},
    Sourced{GemMaterial::CubicZirconia, "cubic-zirconia", 5.80, 5.50, 6.00, 2.150, 0.060},
    Sourced{GemMaterial::Ruby, "ruby", 4.00, 3.97, 4.05, 1.762, 0.018},
    Sourced{GemMaterial::Sapphire, "sapphire", 4.00, 3.95, 4.03, 1.762, 0.018},
    Sourced{GemMaterial::Emerald, "emerald", 2.72, 2.67, 2.78, 1.565, 0.014},
    Sourced{GemMaterial::Aquamarine, "aquamarine", 2.70, 2.68, 2.74, 1.564, 0.014},
    Sourced{GemMaterial::Spinel, "spinel", 3.60, 3.54, 3.63, 1.712, 0.020},
    Sourced{GemMaterial::Topaz, "topaz", 3.53, 3.49, 3.57, 1.609, 0.014},
    Sourced{GemMaterial::Quartz, "quartz", 2.65, 2.65, 2.65, 1.544, 0.013},
    Sourced{GemMaterial::Garnet, "garnet", 4.05, 3.93, 4.30, 1.770, 0.027},
    Sourced{GemMaterial::Tourmaline, "tourmaline", 3.06, 2.82, 3.90, 1.614, 0.017},
    Sourced{GemMaterial::Peridot, "peridot", 3.34, 3.28, 4.39, 1.650, 0.020},
    Sourced{GemMaterial::Tanzanite, "tanzanite", 3.35, 3.35, 3.35, 1.691, 0.012},
};

TEST(GemMaterial, EveryMaterialHasItsSourcedValues) {
    ASSERT_EQ(kGemMaterials.size(), kSourced.size());
    for (const Sourced& sourced : kSourced) {
        SCOPED_TRACE(std::string{sourced.key});
        const GemMaterialFacts& row = facts(sourced.material);
        EXPECT_EQ(row.material, sourced.material);
        EXPECT_EQ(row.key, sourced.key);
        EXPECT_NEAR(row.specific_gravity, sourced.specific_gravity, kTolerance);
        EXPECT_GE(row.specific_gravity, sourced.gravity_low - kTolerance);
        EXPECT_LE(row.specific_gravity, sourced.gravity_high + kTolerance);
        EXPECT_NEAR(row.refractive_index, sourced.refractive_index, kTolerance);
        EXPECT_NEAR(row.dispersion, sourced.dispersion, kTolerance);
    }
}

TEST(GemMaterial, DiamondWeighsTheTradesThreeAndAHalf) {
    // The value every carat estimate of a diamond rests on.
    EXPECT_NEAR(facts(GemMaterial::Diamond).specific_gravity, 3.52, kTolerance);
}

TEST(GemMaterial, KeysAreDistinctLowerCaseWords) {
    for (const GemMaterialFacts& row : kGemMaterials) {
        SCOPED_TRACE(std::string{row.key});
        EXPECT_FALSE(row.key.empty());
        for (const char letter : row.key) {
            EXPECT_TRUE((letter >= 'a' && letter <= 'z') || letter == '-');
        }
        for (const GemMaterialFacts& other : kGemMaterials) {
            if (other.material != row.material) {
                EXPECT_NE(other.key, row.key);
            }
        }
    }
}

TEST(GemMaterial, EveryMaterialIsFoundByItsKeyInEitherCase) {
    for (const GemMaterialFacts& row : kGemMaterials) {
        SCOPED_TRACE(std::string{row.key});
        EXPECT_EQ(parse_gem_material(row.key), row.material);
    }
    EXPECT_EQ(parse_gem_material("Cubic-Zirconia"), GemMaterial::CubicZirconia);
    EXPECT_EQ(parse_gem_material("DIAMOND"), GemMaterial::Diamond);
}

TEST(GemMaterial, AnUnknownKeyIsNoMaterial) {
    for (const std::string_view key : {"", "diamonds", "cubic zirconia", "glass", "diamond "}) {
        SCOPED_TRACE(std::string{key});
        EXPECT_FALSE(parse_gem_material(key).has_value());
    }
}

}  // namespace
}  // namespace lilivy::core
