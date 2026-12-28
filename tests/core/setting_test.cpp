// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/setting.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-6;
constexpr double kStoneSize = 6.0;
/// The most a cabochon's seat may stand off its outline beyond the wire's
/// radius, in millimetres: a 6 mm stone's chords bulge by under 0.004 mm.
constexpr double kChordRoom = 0.01;
/// The most a cabochon's seat may lie off the gallery line, in millimetres,
/// on a 6 mm stone: the line rounds the outline's corners with short chords,
/// which pass within 0.0006 mm of a seat there. Under the chords' bulge,
/// which the line would miss the seats by if it were not moved out for it.
constexpr double kOnLine = 0.001;

Gem stone(Cut cut, double size = kStoneSize, const Frame& frame = Frame::world()) {
    return Gem::make(cut, GemSize::diameter(Millimetres{size}).value(), GemMaterial::Diamond, frame)
        .value();
}

ProngValues values(std::uint32_t count) {
    return {.count = count,
            .wire = Millimetres{0.8},
            .height = Millimetres{0.6},
            .sink = Millimetres{2.0},
            .tip = ProngTip::Round};
}

/// How far `point` is from the closed polygon `points`.
double distance_to(const std::vector<Point2>& points, double x, double y) {
    double nearest = std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Point2& from = points[index];
        const Point2& to = points[(index + 1) % points.size()];
        const double dx = to.x - from.x;
        const double dy = to.y - from.y;
        const double share = std::clamp(
            (((x - from.x) * dx) + ((y - from.y) * dy)) / ((dx * dx) + (dy * dy)), 0.0, 1.0);
        nearest =
            std::min(nearest, std::hypot(x - (from.x + (share * dx)), y - (from.y + (share * dy))));
    }
    return nearest;
}

/// Whether some placement's seat is at (`x`, `y`).
bool has_seat(const std::vector<ProngPlacement>& placements, double x, double y) {
    return std::ranges::any_of(placements, [x, y](const ProngPlacement& placement) {
        return std::hypot(placement.seat.x - x, placement.seat.y - y) < kTolerance;
    });
}

bool symmetric_about_y(Cut cut) { return cut != Cut::Pear && cut != Cut::Heart; }

TEST(ProngPlacements, EveryCutTakesItsStandardCountSeatedAWireRadiusOffItsGirdle) {
    for (const CutFacts& facts : kCuts) {
        SCOPED_TRACE(facts.key);
        const Gem gem = stone(facts.cut);
        const ProngSpec spec = ProngSpec::standard(gem);
        const std::vector<ProngPlacement> placements = prong_placements(gem, spec);
        ASSERT_EQ(placements.size(), spec.values().count);
        const std::vector<Point2> outline = girdle_outline(gem).points;
        const double radius = spec.values().wire.value() / 2.0;
        // A cabochon's seats stand off its outline's chords a little more
        // (ACabochonsSeatsClearItsCurvedBase).
        const double more = family(facts.cut) == CutFamily::Cabochon ? kChordRoom : 0.0;
        for (const ProngPlacement& placement : placements) {
            const double off = distance_to(outline, placement.seat.x, placement.seat.y);
            EXPECT_GE(off, radius - kTolerance);
            EXPECT_LE(off, radius + more + kTolerance);
            EXPECT_NEAR(placement.seat.z, 0.0, kTolerance);
            EXPECT_GT(placement.tip.z, 0.0);
            EXPECT_LT(placement.foot.z, -gem.girdle_thickness().value() / 2.0);
            EXPECT_NEAR(placement.axis.z, 1.0, kTolerance);
            EXPECT_NEAR(placement.tip.x, placement.seat.x, kTolerance);
            EXPECT_NEAR(placement.foot.y, placement.seat.y, kTolerance);
        }
    }
}

TEST(ProngPlacements, AreSymmetricAboutTheFramesAxesWhereTheCutIs) {
    for (const CutFacts& facts : kCuts) {
        SCOPED_TRACE(facts.key);
        const Gem gem = stone(facts.cut);
        const std::vector<ProngPlacement> placements =
            prong_placements(gem, ProngSpec::standard(gem));
        for (const ProngPlacement& placement : placements) {
            // Every cut is symmetric about its length.
            EXPECT_TRUE(has_seat(placements, placement.seat.x, -placement.seat.y));
            if (symmetric_about_y(facts.cut)) {
                EXPECT_TRUE(has_seat(placements, -placement.seat.x, placement.seat.y));
            }
        }
    }
}

TEST(ProngPlacements, ACabochonsSeatsClearItsCurvedBase) {
    // The base is a circle 3 mm about the axis; its outline only passes
    // through points of it, and 6 prongs turned half a step from x fall
    // between them, where the circle bulges past the chord.
    const Gem gem = stone(Cut::RoundCabochon);
    const std::vector<ProngPlacement> placements =
        prong_placements(gem, ProngSpec::make(values(6)).value());
    ASSERT_EQ(placements.size(), 6U);
    const double radius = values(6).wire.value() / 2.0;
    for (const ProngPlacement& placement : placements) {
        const double out = std::hypot(placement.seat.x, placement.seat.y) - (kStoneSize / 2.0);
        EXPECT_GE(out, radius - 1e-9);
        EXPECT_LE(out, radius + kChordRoom);
    }
}

TEST(ProngPlacements, ARoundStonesProngsAreEvenlyTurnedHalfAStep) {
    const Gem gem = stone(Cut::RoundBrilliant);
    const std::vector<ProngPlacement> placements =
        prong_placements(gem, ProngSpec::make(values(5)).value());
    ASSERT_EQ(placements.size(), 5U);
    constexpr double kStep = 2.0 * 3.14159265358979323846 / 5.0;
    for (std::size_t index = 0; index < placements.size(); ++index) {
        const double turn = std::atan2(placements[index].seat.y, placements[index].seat.x);
        const double expected = kStep * (static_cast<double>(index) + 0.5);
        EXPECT_NEAR(std::remainder(turn - expected, 2.0 * 3.14159265358979323846), 0.0, 1e-9);
    }
}

TEST(ProngPlacements, APearsPointAndAMarquisesPointsEachHaveAProng) {
    for (const Cut cut : {Cut::Pear, Cut::Heart, Cut::Marquise}) {
        const Gem gem = stone(cut);
        const ProngSpec spec = ProngSpec::make(values(3)).value();
        const std::vector<ProngPlacement> placements = prong_placements(gem, spec);
        const double half = gem.size().length().value() / 2.0;
        EXPECT_TRUE(has_seat(placements, half + 0.4, 0.0));
        if (cut == Cut::Marquise) {
            EXPECT_TRUE(has_seat(placements, -half - 0.4, 0.0));
        }
    }
}

TEST(ProngPlacements, AStepCutTakesAProngOnEveryCornerWhateverTheCount) {
    for (const Cut cut : {Cut::Princess, Cut::Emerald}) {
        const Gem gem = stone(cut);
        const std::vector<ProngPlacement> placements =
            prong_placements(gem, ProngSpec::make(values(3)).value());
        ASSERT_EQ(placements.size(), least_prongs(cut));
        for (const ProngPlacement& placement : placements) {
            // On a corner: off both axes.
            EXPECT_GT(std::abs(placement.seat.x), 1.0);
            EXPECT_GT(std::abs(placement.seat.y), 1.0);
        }
    }
    EXPECT_EQ(least_prongs(Cut::RoundBrilliant), ProngSpec::kCountMinimum);
}

TEST(ProngPlacements, FollowTheGemsFrame) {
    const Frame frame = Frame::make({.x = 1.0, .y = 2.0, .z = 3.0}, {.x = 0.0, .y = 1.0, .z = 1.0},
                                    {.x = 1.0, .y = 0.0, .z = 0.0})
                            .value();
    const Gem gem = stone(Cut::Oval, kStoneSize, frame);
    const ProngSpec spec = ProngSpec::standard(gem);
    for (const ProngPlacement& placement : prong_placements(gem, spec)) {
        EXPECT_NEAR(placement.axis.y, frame.z().y, kTolerance);
        EXPECT_NEAR(placement.axis.z, frame.z().z, kTolerance);
        // The seat lies in the girdle's plane.
        const double off = ((placement.seat.x - 1.0) * frame.z().x) +
                           ((placement.seat.y - 2.0) * frame.z().y) +
                           ((placement.seat.z - 3.0) * frame.z().z);
        EXPECT_NEAR(off, 0.0, kTolerance);
    }
}

TEST(ProngSpec, StandardFollowsTheStonesSize) {
    const ProngSpec small = ProngSpec::standard(stone(Cut::RoundBrilliant, 1.5));
    EXPECT_EQ(small.values().count, 4U);
    EXPECT_NEAR(small.values().wire.value(), 0.6, 1e-12);
    const ProngSpec large = ProngSpec::standard(stone(Cut::RoundBrilliant, 8.0));
    EXPECT_EQ(large.values().count, 6U);
    EXPECT_NEAR(large.values().wire.value(), 1.0, 1e-12);
    EXPECT_EQ(ProngSpec::standard(stone(Cut::RoundBrilliant, 5.9)).values().count, 4U);
    EXPECT_EQ(ProngSpec::standard(stone(Cut::Princess)).values().count, 4U);
    EXPECT_EQ(ProngSpec::standard(stone(Cut::Pear)).values().count, 6U);
    // Every standard spec is one `make` takes, at the extremes of size too.
    for (const CutFacts& facts : kCuts) {
        for (const double size : {GemSize::kMinimum, 30.0}) {
            if (const auto gem = Gem::make(facts.cut, GemSize::diameter(Millimetres{size}).value(),
                                           GemMaterial::Diamond, Frame::world())) {
                EXPECT_TRUE(ProngSpec::make(ProngSpec::standard(*gem).values()).has_value())
                    << facts.key << " " << size;
            }
        }
    }
}

TEST(ProngSpec, AGivenWireCarriesTheTipAndTheFeetWithIt) {
    // A 1.5 mm round: its standard wire 0.6 mm, the tip 0.6 mm up.
    const Gem gem = stone(Cut::RoundBrilliant, 1.5);
    const ProngSpec standard = ProngSpec::standard(gem);
    const auto thick = ProngSpec::standard(gem, Millimetres{1.5});
    ASSERT_TRUE(thick.has_value());
    EXPECT_EQ(thick->values().count, standard.values().count);
    EXPECT_NEAR(thick->values().wire.value(), 1.5, 1e-12);
    EXPECT_NEAR(thick->values().height.value(), 1.5, 1e-12);
    EXPECT_GE(thick->values().sink.value(), 1.5);
    EXPECT_GE(thick->values().sink.value(), standard.values().sink.value());
    // The same wire as the standard's is the standard.
    const auto same = ProngSpec::standard(gem, standard.values().wire);
    ASSERT_TRUE(same.has_value());
    EXPECT_NEAR(same->values().sink.value(), standard.values().sink.value(), 1e-12);
    EXPECT_EQ(ProngSpec::standard(gem, Millimetres{2.01}).error(), SettingError::OutOfRange);
    EXPECT_EQ(
        ProngSpec::standard(gem, Millimetres{std::numeric_limits<double>::quiet_NaN()}).error(),
        SettingError::NotFinite);
}

TEST(ProngSpec, MakeRefusesValuesOutsideTheRanges) {
    EXPECT_TRUE(ProngSpec::make(values(ProngSpec::kCountMinimum)).has_value());
    EXPECT_TRUE(ProngSpec::make(values(ProngSpec::kCountMaximum)).has_value());
    EXPECT_EQ(ProngSpec::make(values(2)).error(), SettingError::OutOfRange);
    EXPECT_EQ(ProngSpec::make(values(13)).error(), SettingError::OutOfRange);
    ProngValues thin = values(4);
    thin.wire = Millimetres{0.49};
    EXPECT_EQ(ProngSpec::make(thin).error(), SettingError::OutOfRange);
    ProngValues thick = values(4);
    thick.wire = Millimetres{2.01};
    EXPECT_EQ(ProngSpec::make(thick).error(), SettingError::OutOfRange);
    ProngValues low = values(4);
    low.height = Millimetres{-0.01};
    EXPECT_EQ(ProngSpec::make(low).error(), SettingError::OutOfRange);
    ProngValues high = values(4);
    high.height = Millimetres{3.01};
    EXPECT_EQ(ProngSpec::make(high).error(), SettingError::OutOfRange);
    ProngValues shallow = values(4);
    shallow.sink = Millimetres{0.09};
    EXPECT_EQ(ProngSpec::make(shallow).error(), SettingError::OutOfRange);
    ProngValues deep = values(4);
    deep.sink = Millimetres{30.1};
    EXPECT_EQ(ProngSpec::make(deep).error(), SettingError::OutOfRange);
    ProngValues nan = values(4);
    nan.wire = Millimetres{std::numeric_limits<double>::quiet_NaN()};
    EXPECT_EQ(ProngSpec::make(nan).error(), SettingError::NotFinite);
    ProngValues infinite = values(4);
    infinite.sink = Millimetres{std::numeric_limits<double>::infinity()};
    EXPECT_EQ(ProngSpec::make(infinite).error(), SettingError::NotFinite);
}

TEST(Gallery, CheckRefusesARailThatDoesNotFitTheProngs) {
    const ProngSpec spec = ProngSpec::make(values(4)).value();
    EXPECT_TRUE(check_gallery(spec, standard_gallery(spec)).has_value());
    EXPECT_TRUE(check_gallery(spec, {.height = Millimetres{0.0}, .wire = Millimetres{0.8}}));
    EXPECT_EQ(check_gallery(spec, {.height = Millimetres{2.01}, .wire = Millimetres{0.5}}).error(),
              SettingError::OutOfRange);
    EXPECT_EQ(check_gallery(spec, {.height = Millimetres{-0.01}, .wire = Millimetres{0.5}}).error(),
              SettingError::OutOfRange);
    EXPECT_EQ(check_gallery(spec, {.height = Millimetres{1.0}, .wire = Millimetres{0.81}}).error(),
              SettingError::OutOfRange);
    EXPECT_EQ(check_gallery(spec, {.height = Millimetres{1.0}, .wire = Millimetres{0.29}}).error(),
              SettingError::OutOfRange);
    EXPECT_EQ(check_gallery(spec, {.height = Millimetres{std::numeric_limits<double>::quiet_NaN()},
                                   .wire = Millimetres{0.5}})
                  .error(),
              SettingError::NotFinite);
}

TEST(Gallery, OutlineRunsThroughEveryProngAndStaysOffTheGirdle) {
    for (const CutFacts& facts : kCuts) {
        SCOPED_TRACE(facts.key);
        const Gem gem = stone(facts.cut);
        const ProngSpec spec = ProngSpec::standard(gem);
        const double radius = spec.values().wire.value() / 2.0;
        const std::vector<Point2> line = gallery_outline(gem, spec).points;
        const std::vector<Point2> girdle = girdle_outline(gem).points;
        for (std::size_t index = 0; index < line.size(); ++index) {
            const Point2& point = line[index];
            const Point2& next = line[(index + 1) % line.size()];
            EXPECT_GT(std::hypot(next.x - point.x, next.y - point.y), kTolerance);
            EXPECT_GE(distance_to(girdle, point.x, point.y), radius - kTolerance);
        }
        for (const ProngPlacement& placement : prong_placements(gem, spec)) {
            // The rail's centre line passes within the prong; a cabochon's,
            // through its axis.
            EXPECT_LT(distance_to(line, placement.seat.x, placement.seat.y),
                      family(facts.cut) == CutFamily::Cabochon ? kOnLine : radius);
        }
    }
}

}  // namespace
}  // namespace lilivy::core
