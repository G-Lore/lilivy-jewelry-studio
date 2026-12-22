// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/render/optics.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <string>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/gem_material.hpp"

namespace lilivy::render {
namespace {

using core::Alloy;
using core::GemMaterial;

constexpr double kTolerance = 1e-9;

/// The B–G interval a glass of index `n` and Abbe number `v` has: the way
/// back from `abbe_number`, with the wavelengths written out again, so that
/// a line mistaken there does not cancel out here.
double interval_b_to_g(double n, double v) {
    const double f_to_c = (n - 1.0) / v;
    const double cauchy_b = f_to_c / (1.0 / std::pow(0.4861, 2.0) - 1.0 / std::pow(0.6563, 2.0));
    return cauchy_b * (1.0 / std::pow(0.4308, 2.0) - 1.0 / std::pow(0.6867, 2.0));
}

TEST(AbbeNumber, GivesBackTheTablesDispersionForEveryMaterial) {
    for (const core::GemMaterialFacts& gem : core::kGemMaterials) {
        SCOPED_TRACE(std::string{gem.key});
        EXPECT_NEAR(interval_b_to_g(gem.refractive_index, abbe_number(gem.material)),
                    gem.dispersion, kTolerance);
    }
}

// Diamond: 55.3, from the formula F. Peter fitted to his measurements
// (Zeitschrift für Physik 15, 1923). Sapphire: 72.2, as
// physicallybased.info gives it. Our table rounds a dispersion to 0.001,
// which moves diamond's number by up to 0.6 and sapphire's by up to 2.
TEST(AbbeNumber, AgreesWithPublishedNumbers) {
    EXPECT_NEAR(abbe_number(GemMaterial::Diamond), 55.3, 0.6);
    EXPECT_NEAR(abbe_number(GemMaterial::Sapphire), 72.2, 2.0);
}

bool is_share(double channel) { return channel >= 0.0 && channel <= 1.0; }

TEST(MetalColour, EveryAlloyReflectsNoMoreThanItReceives) {
    for (const core::AlloyFacts& each : core::kAlloys) {
        SCOPED_TRACE(std::string{each.key});
        const LinearRgb colour = metal_colour(each.alloy);
        EXPECT_TRUE(is_share(colour.r));
        EXPECT_TRUE(is_share(colour.g));
        EXPECT_TRUE(is_share(colour.b));
        // Every metal here is white or warm.
        EXPECT_GE(colour.r, colour.g);
        EXPECT_GT(colour.g, colour.b);
    }
}

// A channel of L*a*b*, the way colorimetry decodes it.
double decoded(double f) {
    constexpr double kKnee = 6.0 / 29.0;
    return f > kKnee ? f * f * f : 3.0 * kKnee * kKnee * (f - 4.0 / 29.0);
}

/// A colour measured as L*a*b* under D65, in linear sRGB (IEC 61966-2-1).
LinearRgb from_lab(double l, double a, double b) {
    const double fy = (l + 16.0) / 116.0;
    const double x = 0.95047 * decoded(fy + a / 500.0);
    const double y = decoded(fy);
    const double z = 1.08883 * decoded(fy - b / 200.0);
    return {.r = 3.2404542 * x - 1.5371385 * y - 0.4985314 * z,
            .g = -0.9692660 * x + 1.8760108 * y + 0.0415560 * z,
            .b = 0.0556434 * x - 0.2040259 * y + 1.0572252 * z};
}

/// An alloy and the L*a*b* colour docs/rendering.md gives it.
struct Measured {
    Alloy alloy;
    double l;
    double a;
    double b;
};

TEST(MetalColour, IsTheDocumentedLabColour) {
    constexpr std::array kMeasured{
        Measured{.alloy = Alloy::Gold18kRose, .l = 87.7, .a = 8.32, .b = 18.58},   // ISO 5N
        Measured{.alloy = Alloy::Gold14kRose, .l = 86.3, .a = 10.13, .b = 15.57},  // ISO 6N
        Measured{.alloy = Alloy::Gold18kYellow, .l = 90.0, .a = 1.5, .b = 32.0},
        Measured{.alloy = Alloy::Gold14kYellow, .l = 90.0, .a = 0.0, .b = 26.0},
        Measured{.alloy = Alloy::Gold10kYellow, .l = 88.5, .a = 0.0, .b = 20.0},
        Measured{.alloy = Alloy::Gold18kWhite, .l = 84.0, .a = 0.5, .b = 7.0},
        Measured{.alloy = Alloy::Gold14kWhite, .l = 83.5, .a = 0.3, .b = 6.5},
    };
    constexpr double kRounding = 0.001;
    for (const Measured& each : kMeasured) {
        SCOPED_TRACE(std::string{core::facts(each.alloy).key});
        const LinearRgb expected = from_lab(each.l, each.a, each.b);
        const LinearRgb colour = metal_colour(each.alloy);
        EXPECT_NEAR(colour.r, expected.r, kRounding);
        EXPECT_NEAR(colour.g, expected.g, kRounding);
        EXPECT_NEAR(colour.b, expected.b, kRounding);
    }
}

TEST(Absorption, EveryMaterialLetsSomeOfEachColourThrough) {
    for (const core::GemMaterialFacts& gem : core::kGemMaterials) {
        SCOPED_TRACE(std::string{gem.key});
        const Absorption colour = absorption(gem.material);
        for (const double channel :
             {colour.transmitted.r, colour.transmitted.g, colour.transmitted.b}) {
            EXPECT_TRUE(is_share(channel));
            EXPECT_GT(channel, 0.0);  // Its logarithm is taken.
        }
        EXPECT_GT(colour.depth.value(), 0.0);
    }
}

TEST(Absorption, OnlyTheColourlessStonesTakeNothing) {
    for (const core::GemMaterialFacts& gem : core::kGemMaterials) {
        SCOPED_TRACE(std::string{gem.key});
        const LinearRgb light = absorption(gem.material).transmitted;
        const bool colourless =
            gem.material == GemMaterial::Diamond || gem.material == GemMaterial::Moissanite ||
            gem.material == GemMaterial::CubicZirconia || gem.material == GemMaterial::Quartz;
        EXPECT_EQ(light.r >= 1.0 && light.g >= 1.0 && light.b >= 1.0, colourless);
    }
}

TEST(Absorption, TheStrongestChannelNamesTheColour) {
    const LinearRgb ruby = absorption(GemMaterial::Ruby).transmitted;
    EXPECT_GT(ruby.r, ruby.g);
    EXPECT_GT(ruby.r, ruby.b);
    const LinearRgb sapphire = absorption(GemMaterial::Sapphire).transmitted;
    EXPECT_GT(sapphire.b, sapphire.r);
    EXPECT_GT(sapphire.b, sapphire.g);
    const LinearRgb emerald = absorption(GemMaterial::Emerald).transmitted;
    EXPECT_GT(emerald.g, emerald.r);
    EXPECT_GT(emerald.g, emerald.b);
}

}  // namespace
}  // namespace lilivy::render
