// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/gem.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <expected>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-9;

GemSize diameter(double millimetres) { return GemSize::diameter(Millimetres{millimetres}).value(); }

Gem round_diamond(double millimetres) {
    return Gem::make(Cut::RoundBrilliant, diameter(millimetres), GemMaterial::Diamond,
                     Frame::world())
        .value();
}

Transform made(const std::expected<Transform, TransformError>& transform) {
    if (!transform) {
        ADD_FAILURE() << "a transform was refused";
        return Transform::identity();
    }
    return *transform;
}

ProportionValues standard_values() { return standard_proportions(Cut::RoundBrilliant).values(); }

// --- GemSize -------------------------------------------------------------

TEST(GemSize, ADiameterIsItsLengthAndWidth) {
    const GemSize size = diameter(6.5);
    EXPECT_TRUE(size.is_diameter());
    EXPECT_NEAR(size.length().value(), 6.5, kTolerance);
    EXPECT_NEAR(size.width().value(), 6.5, kTolerance);
}

TEST(GemSize, KeepsTheBoundsAndRefusesBeyondThem) {
    EXPECT_TRUE(GemSize::diameter(Millimetres{0.5}).has_value());
    EXPECT_TRUE(GemSize::diameter(Millimetres{30.0}).has_value());
    EXPECT_EQ(GemSize::diameter(Millimetres{0.499}).error(), GemError::SizeOutOfRange);
    EXPECT_EQ(GemSize::diameter(Millimetres{30.001}).error(), GemError::SizeOutOfRange);
    EXPECT_EQ(GemSize::diameter(Millimetres{0.0}).error(), GemError::SizeOutOfRange);
    EXPECT_EQ(GemSize::diameter(Millimetres{-6.5}).error(), GemError::SizeOutOfRange);
    EXPECT_EQ(GemSize::length_width(Millimetres{31.0}, Millimetres{5.0}).error(),
              GemError::SizeOutOfRange);
    EXPECT_EQ(GemSize::length_width(Millimetres{7.0}, Millimetres{0.4}).error(),
              GemError::SizeOutOfRange);
}

TEST(GemSize, RefusesWhatIsNotFinite) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    EXPECT_EQ(GemSize::diameter(Millimetres{nan}).error(), GemError::NotFinite);
    EXPECT_EQ(GemSize::length_width(Millimetres{inf}, Millimetres{5.0}).error(),
              GemError::NotFinite);
}

TEST(GemSize, LengthIsNoShorterThanWidth) {
    const auto size = GemSize::length_width(Millimetres{7.0}, Millimetres{5.0});
    ASSERT_TRUE(size.has_value());
    EXPECT_FALSE(size->is_diameter());
    EXPECT_NEAR(size->length().value(), 7.0, kTolerance);
    EXPECT_NEAR(size->width().value(), 5.0, kTolerance);
    EXPECT_EQ(GemSize::length_width(Millimetres{5.0}, Millimetres{7.0}).error(), GemError::Ratio);
}

// --- parse_gem_size -------------------------------------------------------

TEST(ParseGemSize, ReadsADiameterOrALengthByAWidth) {
    const auto round = parse_gem_size("6.5");
    ASSERT_TRUE(round.has_value());
    EXPECT_TRUE(round->is_diameter());
    EXPECT_NEAR(round->width().value(), 6.5, kTolerance);
    for (const std::string_view text : {"7x5", "7X5"}) {
        SCOPED_TRACE(std::string{text});
        const auto oval = parse_gem_size(text);
        ASSERT_TRUE(oval.has_value());
        EXPECT_FALSE(oval->is_diameter());
        EXPECT_NEAR(oval->length().value(), 7.0, kTolerance);
        EXPECT_NEAR(oval->width().value(), 5.0, kTolerance);
    }
    EXPECT_TRUE(parse_gem_size(".5").has_value());
}

TEST(ParseGemSize, RefusesWhatIsNotASize) {
    EXPECT_EQ(parse_gem_size("0").error(), GemError::SizeOutOfRange);
    EXPECT_EQ(parse_gem_size("5x7").error(), GemError::Ratio);
    for (const std::string_view text : {"x5", "7x", "", "x", "7x5x3", "-6.5", "6.5mm", " 6.5",
                                        "inf", "nan", "7*5", "7xx5", "1e1", "7e0x5", "6.5E0"}) {
        SCOPED_TRACE(std::string{text});
        EXPECT_EQ(parse_gem_size(text).error(), GemError::Malformed);
    }
}

// --- Cuts --------------------------------------------------------------------

TEST(Cut, EveryCutIsFoundByItsKeyInEitherCase) {
    for (const CutFacts& row : kCuts) {
        SCOPED_TRACE(std::string{row.key});
        EXPECT_EQ(facts(row.cut).key, row.key);
        EXPECT_EQ(parse_cut(row.key), row.cut);
        std::string upper{row.key};
        std::ranges::transform(upper, upper.begin(), [](char letter) {
            return letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter;
        });
        EXPECT_EQ(parse_cut(upper), row.cut);
    }
    EXPECT_EQ(parse_cut("Round"), Cut::RoundBrilliant);
}

TEST(Cut, KeysAreDistinctLowerCaseWords) {
    for (const CutFacts& row : kCuts) {
        SCOPED_TRACE(std::string{row.key});
        EXPECT_FALSE(row.key.empty());
        for (const char letter : row.key) {
            EXPECT_TRUE((letter >= 'a' && letter <= 'z') || letter == '-');
        }
        for (const CutFacts& other : kCuts) {
            if (other.cut != row.cut) {
                EXPECT_NE(other.key, row.key);
            }
        }
    }
}

TEST(Cut, AnUnknownKeyIsNoCut) {
    for (const std::string_view key : {"", "rond", "round ", " round", "round-brilliant", "r"}) {
        SCOPED_TRACE(std::string{key});
        EXPECT_FALSE(parse_cut(key).has_value());
    }
}

// --- Proportions -----------------------------------------------------------

TEST(Proportions, TheBrilliantsShareTheRounds) {
    for (const Cut cut : {Cut::Oval, Cut::Pear, Cut::Marquise, Cut::Cushion, Cut::Heart}) {
        EXPECT_NEAR(standard_proportions(cut).values().table, standard_values().table, 0.0);
        EXPECT_NEAR(standard_proportions(cut).values().crown_angle.value(),
                    standard_values().crown_angle.value(), 0.0);
    }
}

TEST(Proportions, EachCutsStandardIsOfItsFamily) {
    for (const CutFacts& each : kCuts) {
        SCOPED_TRACE(each.key);
        EXPECT_EQ(standard_proportions(each.cut).family(), family(each.cut));
        // And within its family's ranges, as `make` would have it.
        const auto made =
            Proportions::make(family(each.cut), standard_proportions(each.cut).values());
        EXPECT_TRUE(made.has_value());
    }
    EXPECT_EQ(family(Cut::Heart), CutFamily::Brilliant);
    EXPECT_EQ(family(Cut::Emerald), CutFamily::Step);
    EXPECT_EQ(family(Cut::Princess), CutFamily::Step);
    EXPECT_EQ(family(Cut::OvalCabochon), CutFamily::Cabochon);
}

TEST(Proportions, TheStepCutsAndCabochonsAreTheCitedOnes) {
    // Copied from the sources gem.hpp and docs/gems.md cite.
    for (const Cut cut : {Cut::Emerald, Cut::Asscher, Cut::Baguette}) {
        const ProportionValues values = standard_proportions(cut).values();
        EXPECT_NEAR(values.table, 0.60, kTolerance);
        EXPECT_NEAR(values.crown_angle.value(), 35.0, kTolerance);
        EXPECT_NEAR(values.pavilion_angle.value(), 54.0, kTolerance);
        EXPECT_NEAR(values.girdle, 0.02, kTolerance);
        EXPECT_NEAR(values.culet, 0.0, kTolerance);
    }
    const ProportionValues princess = standard_proportions(Cut::Princess).values();
    EXPECT_NEAR(princess.table, 0.65, kTolerance);
    EXPECT_NEAR(princess.crown_angle.value(), 35.0, kTolerance);
    EXPECT_NEAR(princess.pavilion_angle.value(), 54.0, kTolerance);
    for (const Cut cut : {Cut::RoundCabochon, Cut::OvalCabochon}) {
        const ProportionValues values = standard_proportions(cut).values();
        EXPECT_NEAR(values.crown_angle.value(), 70.0, kTolerance);
        EXPECT_NEAR(values.table + values.pavilion_angle.value() + values.girdle + values.star +
                        values.lower_half + values.culet,
                    0.0, 0.0);
    }
}

TEST(Proportions, AStepCutsAndACabochonsAreRefusedOutsideTheirRanges) {
    const ProportionValues step = standard_proportions(Cut::Emerald).values();
    const auto refused = [](CutFamily family, ProportionValues values) {
        return Proportions::make(family, values).error() == GemError::ProportionsOutOfRange;
    };
    ProportionValues bad = step;
    bad.table = Proportions::kStepTableMaximum + 0.001;
    EXPECT_TRUE(refused(CutFamily::Step, bad));
    bad = step;
    bad.pavilion_angle = Degrees{Proportions::kStepPavilionAngleMinimum - 0.1};
    EXPECT_TRUE(refused(CutFamily::Step, bad));
    bad = step;
    bad.star = 0.5;  // A step cut has no stars.
    EXPECT_TRUE(refused(CutFamily::Step, bad));
    // The same numbers are no brilliant's: its pavilion is past 43°.
    EXPECT_TRUE(refused(CutFamily::Brilliant, step));

    const ProportionValues cabochon = standard_proportions(Cut::RoundCabochon).values();
    bad = cabochon;
    bad.crown_angle = Degrees{Proportions::kDomeAngleMaximum + 0.1};
    EXPECT_TRUE(refused(CutFamily::Cabochon, bad));
    bad = cabochon;
    bad.girdle = 0.02;  // No girdle.
    EXPECT_TRUE(refused(CutFamily::Cabochon, bad));
    EXPECT_TRUE(Proportions::make(CutFamily::Cabochon, cabochon).has_value());
    // The brilliant factory is the brilliant family's.
    EXPECT_EQ(Proportions::make(standard_values())->family(), CutFamily::Brilliant);
}

TEST(Proportions, TheStandardRatiosAreTheCitedOnes) {
    // Copied from the sources gem.hpp and docs/gems.md cite.
    EXPECT_NEAR(standard_ratio(Cut::RoundBrilliant), 1.0, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::Oval), 1.45, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::Pear), 1.60, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::Marquise), 2.00, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::Cushion), 1.00, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::Heart), 1.00, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::Emerald), 1.40, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::Asscher), 1.00, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::Baguette), 2.00, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::Princess), 1.00, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::RoundCabochon), 1.00, kTolerance);
    EXPECT_NEAR(standard_ratio(Cut::OvalCabochon), 8.0 / 6.0, kTolerance);
    EXPECT_NEAR(maximum_ratio(Cut::Asscher), 1.05, kTolerance);
    EXPECT_NEAR(maximum_ratio(Cut::Princess), 1.05, kTolerance);
    EXPECT_NEAR(maximum_ratio(Cut::Baguette), 5.0, kTolerance);
    // And each is within the longest its cut is made.
    for (const CutFacts& each : kCuts) {
        EXPECT_LE(standard_ratio(each.cut), maximum_ratio(each.cut)) << each.key;
    }
}

TEST(Proportions, TheRoundBrilliantsAreTheCitedOnes) {
    // Copied from the sources gem.hpp and docs/gems.md cite.
    const ProportionValues values = standard_values();
    EXPECT_NEAR(values.table, 0.56, kTolerance);
    EXPECT_NEAR(values.crown_angle.value(), 34.5, kTolerance);
    EXPECT_NEAR(values.pavilion_angle.value(), 40.75, kTolerance);
    EXPECT_NEAR(values.girdle, 0.03, kTolerance);
    EXPECT_NEAR(values.star, 0.50, kTolerance);
    EXPECT_NEAR(values.lower_half, 0.80, kTolerance);
    EXPECT_NEAR(values.culet, 0.0, kTolerance);
    EXPECT_TRUE(Proportions::make(values).has_value());  // Inside its own ranges.
}

TEST(Proportions, RefusesEachValueOutsideItsRange) {
    const ProportionValues base = standard_values();
    std::vector<ProportionValues> outside(14, base);
    outside.at(0).table = Proportions::kTableMinimum - 0.01;
    outside.at(1).table = Proportions::kTableMaximum + 0.01;
    outside.at(2).crown_angle = Degrees{Proportions::kCrownAngleMinimum - 0.1};
    outside.at(3).crown_angle = Degrees{Proportions::kCrownAngleMaximum + 0.1};
    outside.at(4).pavilion_angle = Degrees{Proportions::kPavilionAngleMinimum - 0.1};
    outside.at(5).pavilion_angle = Degrees{Proportions::kPavilionAngleMaximum + 0.1};
    outside.at(6).girdle = Proportions::kGirdleMinimum - 0.001;
    outside.at(7).girdle = Proportions::kGirdleMaximum + 0.001;
    outside.at(8).star = Proportions::kStarMinimum - 0.01;
    outside.at(9).star = Proportions::kStarMaximum + 0.01;
    outside.at(10).lower_half = Proportions::kLowerHalfMinimum - 0.01;
    outside.at(11).lower_half = Proportions::kLowerHalfMaximum + 0.01;
    outside.at(12).culet = -0.001;
    outside.at(13).culet = Proportions::kCuletMaximum + 0.001;
    for (std::size_t index = 0; index < outside.size(); ++index) {
        SCOPED_TRACE(index);
        EXPECT_EQ(Proportions::make(outside.at(index)).error(), GemError::ProportionsOutOfRange);
    }
    ProportionValues not_finite = base;
    not_finite.crown_angle = Degrees{std::numeric_limits<double>::quiet_NaN()};
    EXPECT_EQ(Proportions::make(not_finite).error(), GemError::NotFinite);
}

// --- Gem -------------------------------------------------------------------

TEST(Gem, ARoundBrilliantKeepsWhatItWasMadeWith) {
    const auto frame =
        Frame::make(Point3{.x = 1.0, .y = 2.0, .z = 3.0}, Vector3{.x = 0.0, .y = 1.0, .z = 0.0},
                    Vector3{.x = 1.0, .y = 0.0, .z = 0.0});
    ASSERT_TRUE(frame.has_value());
    const auto gem = Gem::make(Cut::RoundBrilliant, diameter(4.0), GemMaterial::Sapphire, *frame);
    ASSERT_TRUE(gem.has_value());
    EXPECT_EQ(gem->cut(), Cut::RoundBrilliant);
    EXPECT_EQ(gem->material(), GemMaterial::Sapphire);
    EXPECT_NEAR(gem->size().width().value(), 4.0, kTolerance);
    EXPECT_NEAR(gem->frame().origin().z, 3.0, kTolerance);
    EXPECT_NEAR(gem->frame().z().y, 1.0, kTolerance);
    EXPECT_NEAR(gem->proportions().values().table, 0.56, kTolerance);
}

TEST(Gem, EveryCutCanBeMade) {
    for (const CutFacts& each : kCuts) {
        SCOPED_TRACE(each.key);
        const auto gem = Gem::make(each.cut, diameter(6.0), GemMaterial::Diamond, Frame::world());
        ASSERT_TRUE(gem.has_value());
        EXPECT_NEAR(gem->size().length().value(), 6.0, kTolerance);
        EXPECT_NEAR(gem->size().width().value(), 6.0 / standard_ratio(each.cut), kTolerance);
    }
}

TEST(Gem, ProportionsOfAnotherFamilyAreRefused) {
    const auto size = GemSize::length_width(Millimetres{7.0}, Millimetres{5.0});
    ASSERT_TRUE(size.has_value());
    EXPECT_EQ(Gem::make(Cut::Emerald, *size, GemMaterial::Diamond, Frame::world(),
                        standard_proportions(Cut::RoundBrilliant))
                  .error(),
              GemError::ProportionsOutOfRange);
    EXPECT_EQ(Gem::make(Cut::Oval, *size, GemMaterial::Diamond, Frame::world(),
                        standard_proportions(Cut::OvalCabochon))
                  .error(),
              GemError::ProportionsOutOfRange);
    EXPECT_TRUE(Gem::make(Cut::Baguette, *size, GemMaterial::Diamond, Frame::world(),
                          standard_proportions(Cut::Princess))
                    .has_value());
}

TEST(Gem, ARoundTakesOneDiameter) {
    const auto oval_size = GemSize::length_width(Millimetres{7.0}, Millimetres{5.0});
    ASSERT_TRUE(oval_size.has_value());
    const auto square = GemSize::length_width(Millimetres{6.0}, Millimetres{6.0});
    ASSERT_TRUE(square.has_value());
    for (const Cut cut : {Cut::RoundBrilliant, Cut::RoundCabochon}) {
        SCOPED_TRACE(facts(cut).key);
        EXPECT_TRUE(takes_one_diameter(cut));
        EXPECT_EQ(Gem::make(cut, *oval_size, GemMaterial::Diamond, Frame::world()).error(),
                  GemError::Ratio);
        // A length and a width that agree are a diameter.
        EXPECT_TRUE(Gem::make(cut, *square, GemMaterial::Diamond, Frame::world()).has_value());
        // And one number is kept as it was given.
        const auto gem = Gem::make(cut, diameter(6.0), GemMaterial::Diamond, Frame::world());
        ASSERT_TRUE(gem.has_value());
        EXPECT_TRUE(gem->size().is_diameter());
    }
    EXPECT_FALSE(takes_one_diameter(Cut::Asscher));
}

TEST(Gem, ACabochonHasNoGirdle) {
    const auto gem =
        Gem::make(Cut::RoundCabochon, diameter(8.0), GemMaterial::Quartz, Frame::world());
    ASSERT_TRUE(gem.has_value());
    EXPECT_NEAR(gem->girdle_thickness().value(), 0.0, 0.0);
}

TEST(Gem, AFancyCutTakesALengthAndAWidth) {
    const auto size = GemSize::length_width(Millimetres{7.0}, Millimetres{5.0});
    ASSERT_TRUE(size.has_value());
    for (const Cut cut : {Cut::Oval, Cut::Pear, Cut::Marquise, Cut::Cushion, Cut::Heart}) {
        const auto gem = Gem::make(cut, *size, GemMaterial::Ruby, Frame::world());
        ASSERT_TRUE(gem.has_value());
        EXPECT_EQ(gem->cut(), cut);
        EXPECT_NEAR(gem->size().length().value(), 7.0, kTolerance);
        EXPECT_NEAR(gem->size().width().value(), 5.0, kTolerance);
        EXPECT_FALSE(gem->size().is_diameter());
        // The girdle is its share of the width.
        EXPECT_NEAR(gem->girdle_thickness().value(), 0.03 * 5.0, kTolerance);
    }
}

TEST(Gem, AFancyCutGivenOneSizeTakesItAsItsLength) {
    const auto gem = Gem::make(Cut::Oval, diameter(7.25), GemMaterial::Diamond, Frame::world());
    ASSERT_TRUE(gem.has_value());
    EXPECT_NEAR(gem->size().length().value(), 7.25, kTolerance);
    EXPECT_NEAR(gem->size().width().value(), 5.0, kTolerance);  // 7.25 / 1.45
    EXPECT_FALSE(gem->size().is_diameter());
    // Too narrow for a gem at the ratio: refused as any size out of range.
    EXPECT_EQ(Gem::make(Cut::Marquise, diameter(0.9), GemMaterial::Diamond, Frame::world()).error(),
              GemError::SizeOutOfRange);
}

TEST(Gem, ACutIsMadeAtEveryWidthItsLengthLeaves) {
    const auto made = [](Cut cut, double length, double width) {
        const auto size = GemSize::length_width(Millimetres{length}, Millimetres{width});
        return size.has_value() &&
               Gem::make(cut, *size, GemMaterial::Diamond, Frame::world()).has_value();
    };
    for (const CutFacts& each : kCuts) {
        SCOPED_TRACE(each.key);
        for (const double length : {GemSize::kMinimum, 0.7, 1.3, 7.0, 11.11, GemSize::kMaximum}) {
            SCOPED_TRACE(length);
            const GemWidths widths = gem_widths(each.cut, Millimetres{length});
            const double least = widths.least.value();
            EXPECT_NEAR(widths.most.value(), length, kTolerance);
            EXPECT_LE(least, length);
            EXPECT_TRUE(made(each.cut, length, least));
            EXPECT_TRUE(made(each.cut, length, length));
            // And at no less.
            EXPECT_FALSE(made(each.cut, length, least * 0.999));
        }
    }
}

TEST(Gem, AFancyCutIsMadeNoLongerThanItsMaximumRatio) {
    for (const Cut cut :
         {Cut::Oval, Cut::Pear, Cut::Marquise, Cut::Cushion, Cut::Heart, Cut::Emerald, Cut::Asscher,
          Cut::Baguette, Cut::Princess, Cut::OvalCabochon}) {
        SCOPED_TRACE(facts(cut).key);
        const double longest = maximum_ratio(cut);
        const auto at_most = GemSize::length_width(Millimetres{4.0 * longest}, Millimetres{4.0});
        ASSERT_TRUE(at_most.has_value());
        EXPECT_TRUE(Gem::make(cut, *at_most, GemMaterial::Diamond, Frame::world()).has_value());
        const auto beyond =
            GemSize::length_width(Millimetres{4.0 * longest * 1.001}, Millimetres{4.0});
        ASSERT_TRUE(beyond.has_value());
        EXPECT_EQ(Gem::make(cut, *beyond, GemMaterial::Diamond, Frame::world()).error(),
                  GemError::Ratio);
    }
}

TEST(Gem, TheGirdleNeverThinsBelowItsMinimum) {
    EXPECT_NEAR(round_diamond(6.5).girdle_thickness().value(), 0.03 * 6.5, kTolerance);
    // 3 % of 0.5 mm is 0.015 mm: the minimum takes over.
    EXPECT_NEAR(round_diamond(0.5).girdle_thickness().value(), Gem::kMinimumGirdle, kTolerance);
}

// --- transformed -------------------------------------------------------------

TEST(Transformed, AMoveMovesTheFrameOnly) {
    const Gem gem = round_diamond(6.5);
    const auto moved =
        transformed(gem, made(Transform::translation(Vector3{.x = 1.0, .y = -2.0, .z = 0.5})));
    ASSERT_TRUE(moved.has_value());
    EXPECT_NEAR(moved->frame().origin().x, 1.0, kTolerance);
    EXPECT_NEAR(moved->frame().origin().y, -2.0, kTolerance);
    EXPECT_NEAR(moved->frame().origin().z, 0.5, kTolerance);
    EXPECT_NEAR(moved->frame().z().z, 1.0, kTolerance);
    EXPECT_NEAR(moved->size().width().value(), 6.5, kTolerance);
    EXPECT_EQ(moved->material(), GemMaterial::Diamond);
}

TEST(Transformed, ARotationTurnsTheFrame) {
    const Gem gem = round_diamond(6.5);
    // A quarter turn about +x through (0, 1, 0): the origin goes to
    // (0, 1, -1), the table normal +z to -y, the x axis stays.
    const auto turned = transformed(
        gem, made(Transform::rotation(Point3{.x = 0.0, .y = 1.0, .z = 0.0},
                                      Vector3{.x = 1.0, .y = 0.0, .z = 0.0}, Degrees{90.0})));
    ASSERT_TRUE(turned.has_value());
    EXPECT_NEAR(turned->frame().origin().y, 1.0, kTolerance);
    EXPECT_NEAR(turned->frame().origin().z, -1.0, kTolerance);
    EXPECT_NEAR(turned->frame().z().y, -1.0, kTolerance);
    EXPECT_NEAR(turned->frame().x().x, 1.0, kTolerance);
    EXPECT_NEAR(turned->size().width().value(), 6.5, kTolerance);
}

TEST(Transformed, AScaleScalesTheSizeAndMovesTheOrigin) {
    const Gem gem = round_diamond(6.5);
    const auto scaled =
        transformed(gem, made(Transform::scale(Point3{.x = 1.0, .y = 0.0, .z = 0.0}, 2.0)));
    ASSERT_TRUE(scaled.has_value());
    EXPECT_NEAR(scaled->size().width().value(), 13.0, kTolerance);
    EXPECT_TRUE(scaled->size().is_diameter());
    EXPECT_NEAR(scaled->frame().origin().x, -1.0, kTolerance);
    EXPECT_NEAR(scaled->frame().z().z, 1.0, kTolerance);  // Still a unit axis.
}

TEST(Transformed, AScaleOutOfRangeIsRefused) {
    const Gem gem = round_diamond(6.5);
    const Point3 centre{.x = 0.0, .y = 0.0, .z = 0.0};
    EXPECT_EQ(transformed(gem, made(Transform::scale(centre, 5.0))).error(),
              GemError::SizeOutOfRange);
    EXPECT_EQ(transformed(gem, made(Transform::scale(centre, 0.05))).error(),
              GemError::SizeOutOfRange);
}

// --- Gem identity and roles -------------------------------------------------

TEST(Gem, ACopyIsTheSameGemAndAMovedOneIsNot) {
    const Gem gem = round_diamond(6.5);
    const Gem copy = gem;
    EXPECT_TRUE(copy == gem);
    const auto moved =
        transformed(gem, made(Transform::translation(Vector3{.x = 0.0, .y = 0.0, .z = 1e-9})));
    ASSERT_TRUE(moved.has_value());
    EXPECT_FALSE(*moved == gem);
    const Gem ruby =
        Gem::make(Cut::RoundBrilliant, diameter(6.5), GemMaterial::Ruby, Frame::world()).value();
    EXPECT_FALSE(ruby == gem);
    EXPECT_FALSE(round_diamond(6.6) == gem);
}

TEST(BodyRole, EveryRoleButAGemIsABodyRole) {
    EXPECT_EQ(body_role(Plain{}), BodyRole{Plain{}});
    EXPECT_EQ(body_role(Metal{.alloy = Alloy::Platinum950}),
              BodyRole{Metal{.alloy = Alloy::Platinum950}});
    EXPECT_FALSE(body_role(round_diamond(6.5)).has_value());
}

// A union keeps the metal whatever the order of its inputs, and refuses two
// alloys, naming the first metal's and the first that differs.
TEST(UnitedRole, KeepsTheOneAlloyAndRefusesTwo) {
    const BodyRole plain = Plain{};
    const BodyRole silver = Metal{.alloy = Alloy::Sterling925};
    const BodyRole platinum = Metal{.alloy = Alloy::Platinum950};
    const auto united = [](const std::vector<BodyRole>& roles) { return united_role(roles); };
    EXPECT_EQ(united({}), BodyRole{Plain{}});
    EXPECT_EQ(united({plain}), plain);
    EXPECT_EQ(united({silver}), silver);
    EXPECT_EQ(united({plain, plain}), plain);
    EXPECT_EQ(united({plain, silver}), silver);
    EXPECT_EQ(united({silver, plain}), silver);
    EXPECT_EQ(united({silver, plain, silver}), silver);
    const auto mixed = united({plain, silver, plain, platinum, silver});
    ASSERT_FALSE(mixed.has_value());
    EXPECT_EQ(mixed.error(),
              (MixedAlloys{.first = Alloy::Sterling925, .second = Alloy::Platinum950}));
}

}  // namespace
}  // namespace lilivy::core
