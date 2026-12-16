// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/core/spacing.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-6;
/// How far past its distance the halo line may stand round a corner: its
/// arcs are drawn as chords touching them, 5° apart.
constexpr double kArcRoom = 0.01;
/// How far a halo prong stands off the girdles it holds, in millimetres.
constexpr double kProngClearance = 0.005;

Gem centre_stone(Cut cut, const GemSize& size, const Frame& frame = Frame::world()) {
    return Gem::make(cut, size, GemMaterial::Diamond, frame).value();
}

Gem centre_stone(Cut cut, double size, const Frame& frame = Frame::world()) {
    return centre_stone(cut, GemSize::diameter(Millimetres{size}).value(), frame);
}

HaloSpec halo_of(double stone, double gap = HaloSpec::kStandardGap, double depth = 0.0) {
    return HaloSpec::make({.stone = Millimetres{stone},
                           .centre_gap = Millimetres{gap},
                           .stone_gap = Millimetres{gap},
                           .depth = Millimetres{depth}})
        .value();
}

HaloLayout layout_of(const Gem& centre, const HaloSpec& halo) {
    const Gem probe = centre_stone(Cut::RoundBrilliant, halo.values().stone.value());
    return halo_stations(centre, halo, ProngSpec::standard(probe)).value();
}

double distance(const Point3& from, const Point3& to) {
    return std::hypot(to.x - from.x, to.y - from.y, to.z - from.z);
}

/// How far (`x`, `y`) is from the closed polygon `points`.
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

/// How far a round brilliant `stone` across reaches from its centre: its
/// girdle polygon's furthest point.
double reach_of(double stone) {
    double reach = 0.0;
    for (const Point2& point : girdle_outline(centre_stone(Cut::RoundBrilliant, stone)).points) {
        reach = std::max(reach, std::hypot(point.x, point.y));
    }
    return reach;
}

/// The most stones whose equal chords round a circle of `radius` are each
/// `pitch` long at least.
std::size_t ring_count(double radius, double pitch) {
    std::size_t count = 0;
    for (std::size_t try_count = 2; try_count < 1000; ++try_count) {
        if (2.0 * radius * std::sin(std::numbers::pi / static_cast<double>(try_count)) >= pitch) {
            count = try_count;
        }
    }
    return count;
}

/// Whether two segments cross, touching ends apart.
bool cross(const Point2& a, const Point2& b, const Point2& c, const Point2& d) {
    const auto side = [](const Point2& p, const Point2& q, const Point2& r) {
        return ((q.x - p.x) * (r.y - p.y)) - ((q.y - p.y) * (r.x - p.x));
    };
    const double d1 = side(c, d, a);
    const double d2 = side(c, d, b);
    const double d3 = side(a, b, c);
    const double d4 = side(a, b, d);
    return ((d1 > 0.0 && d2 < 0.0) || (d1 < 0.0 && d2 > 0.0)) &&
           ((d3 > 0.0 && d4 < 0.0) || (d3 < 0.0 && d4 > 0.0));
}

bool crosses_itself(const std::vector<Point2>& points) {
    const std::size_t count = points.size();
    for (std::size_t first = 0; first < count; ++first) {
        for (std::size_t second = first + 2; second < count; ++second) {
            if (first == 0 && second == count - 1) {
                continue;  // Neighbours round the loop.
            }
            if (cross(points[first], points[(first + 1) % count], points[second],
                      points[(second + 1) % count])) {
                return true;
            }
        }
    }
    return false;
}

TEST(HaloSpec, MakeRefusesValuesOutsideTheRanges) {
    const HaloValues fine{.stone = Millimetres{1.0},
                          .centre_gap = Millimetres{0.15},
                          .stone_gap = Millimetres{0.15},
                          .depth = Millimetres{0.0}};
    EXPECT_TRUE(HaloSpec::make(fine));
    const auto refused = [&fine](auto change) {
        HaloValues values = fine;
        change(values);
        return HaloSpec::make(values).error();
    };
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(refused([nan](HaloValues& v) { v.stone = Millimetres{nan}; }),
              SettingError::NotFinite);
    EXPECT_EQ(refused([nan](HaloValues& v) { v.depth = Millimetres{nan}; }),
              SettingError::NotFinite);
    EXPECT_EQ(refused([](HaloValues& v) { v.stone = Millimetres{0.49}; }),
              SettingError::OutOfRange);
    EXPECT_EQ(refused([](HaloValues& v) { v.stone = Millimetres{5.01}; }),
              SettingError::OutOfRange);
    EXPECT_EQ(refused([](HaloValues& v) { v.centre_gap = Millimetres{-0.01}; }),
              SettingError::OutOfRange);
    EXPECT_EQ(refused([](HaloValues& v) { v.stone_gap = Millimetres{2.01}; }),
              SettingError::OutOfRange);
    EXPECT_EQ(refused([](HaloValues& v) { v.depth = Millimetres{-0.01}; }),
              SettingError::OutOfRange);
    EXPECT_EQ(refused([](HaloValues& v) { v.depth = Millimetres{5.01}; }),
              SettingError::OutOfRange);
    // The bounds themselves are taken.
    EXPECT_TRUE(HaloSpec::make({.stone = Millimetres{0.5},
                                .centre_gap = Millimetres{0.0},
                                .stone_gap = Millimetres{2.0},
                                .depth = Millimetres{5.0}}));
}

TEST(HaloSpec, StandardTakesTheMiddleOfTheOwnersGaps) {
    const HaloValues values = HaloSpec::standard(Millimetres{0.8}).value().values();
    EXPECT_DOUBLE_EQ(values.stone.value(), 0.8);
    EXPECT_DOUBLE_EQ(values.centre_gap.value(), 0.15);
    EXPECT_DOUBLE_EQ(values.stone_gap.value(), 0.15);
    EXPECT_DOUBLE_EQ(values.depth.value(), 0.0);
    EXPECT_EQ(HaloSpec::standard(Millimetres{0.3}).error(), SettingError::OutOfRange);
}

TEST(HaloStations, ARoundCentreTakesTheCountOfTheClosedSpacingFormula) {
    struct Case {
        double centre;
        double stone;
        std::size_t count;
    };
    for (const Case& given : {Case{.centre = 6.5, .stone = 1.3, .count = 17},
                              Case{.centre = 1.5, .stone = 0.8, .count = 8}}) {
        SCOPED_TRACE(given.centre);
        const Gem centre = centre_stone(Cut::RoundBrilliant, given.centre);
        const HaloSpec halo = halo_of(given.stone);
        const HaloLayout layout = layout_of(centre, halo);
        // The line is a circle to within its corners: the formula gives
        // one count over the whole band it lies in.
        double nearest = std::numeric_limits<double>::infinity();
        double furthest = 0.0;
        for (const Point2& point : halo_line(centre, halo).points) {
            nearest = std::min(nearest, std::hypot(point.x, point.y));
            furthest = std::max(furthest, std::hypot(point.x, point.y));
        }
        const double pitch = (2.0 * reach_of(given.stone)) + HaloSpec::kStandardGap;
        ASSERT_EQ(ring_count(nearest, pitch), ring_count(furthest, pitch));
        EXPECT_EQ(layout.stones.size(), ring_count(nearest, pitch));
        EXPECT_EQ(layout.stones.size(), given.count);
        EXPECT_EQ(layout.prongs.size(), given.count);
        EXPECT_EQ(layout.rail.points.size(), given.count);
    }
}

TEST(HaloStations, AnOvalTakesAsManyAsItsLineHasRoomFor) {
    const Gem centre =
        centre_stone(Cut::Oval, GemSize::length_width(Millimetres{8.0}, Millimetres{6.0}).value());
    const HaloSpec halo = halo_of(1.3);
    const HaloLayout layout = layout_of(centre, halo);
    const std::vector<Point2> line = halo_line(centre, halo).points;
    double perimeter = 0.0;
    for (std::size_t index = 0; index < line.size(); ++index) {
        const Point2& to = line[(index + 1) % line.size()];
        perimeter += std::hypot(to.x - line[index].x, to.y - line[index].y);
    }
    // A chord is never longer than the line it spans; on so gentle a curve
    // it is shorter by far less than a stone over the whole loop.
    const double pitch = (2.0 * reach_of(1.3)) + HaloSpec::kStandardGap;
    const auto count = static_cast<double>(layout.stones.size());
    EXPECT_LE(count, perimeter / pitch);
    EXPECT_GE(count, std::floor(perimeter / pitch) - 1.0);
    EXPECT_GT(layout.stones.size(), 12U);
}

TEST(HaloStations, NoStoneComesNearerTheCentreThanTheGap) {
    // Bite: a line moved out by the gap alone, without the stone's reach,
    // puts every girdle over the centre's.
    for (const CutFacts& facts : kCuts) {
        SCOPED_TRACE(facts.key);
        const Gem centre = centre_stone(facts.cut, 6.0);
        const HaloLayout layout = layout_of(centre, halo_of(1.0));
        ASSERT_GE(layout.stones.size(), 3U);
        for (const Gem& stone : layout.stones) {
            const double gap = girdle_gap(centre, stone).value();
            EXPECT_GE(gap, HaloSpec::kStandardGap - kTolerance);
        }
    }
}

TEST(HaloStations, ARoundCentresStonesKeepTheGapAndNoMore) {
    const Gem centre = centre_stone(Cut::RoundBrilliant, 6.5);
    const HaloLayout layout = layout_of(centre, halo_of(1.3));
    for (const Gem& stone : layout.stones) {
        EXPECT_NEAR(girdle_gap(centre, stone).value(), HaloSpec::kStandardGap, kArcRoom);
    }
}

TEST(HaloStations, NeighboursAreEvenlySpacedAndEveryPairKeepsTheGap) {
    for (const CutFacts& facts : kCuts) {
        SCOPED_TRACE(facts.key);
        const Gem centre = centre_stone(facts.cut, 6.0);
        const HaloLayout layout = layout_of(centre, halo_of(1.0));
        const std::vector<Gem>& stones = layout.stones;
        ASSERT_GE(stones.size(), 3U);
        const double first = distance(stones[0].frame().origin(), stones[1].frame().origin());
        for (std::size_t index = 0; index < stones.size(); ++index) {
            const Gem& next = stones[(index + 1) % stones.size()];
            EXPECT_NEAR(distance(stones[index].frame().origin(), next.frame().origin()), first,
                        kTolerance);
            for (std::size_t other = index + 1; other < stones.size(); ++other) {
                EXPECT_GE(girdle_gap(stones[index], stones[other]).value(),
                          HaloSpec::kStandardGap - kTolerance);
            }
        }
    }
}

TEST(HaloLine, KeepsItsDistanceFromEveryCutsOutlineAndNeverCrossesItself) {
    // The heart's cleft is where the sides moved out cross: what comes
    // nearer is cut away.
    const double reach = HaloSpec::kStandardGap + reach_of(1.0);
    for (const CutFacts& facts : kCuts) {
        SCOPED_TRACE(facts.key);
        const Gem centre = centre_stone(facts.cut, 6.0);
        const std::vector<Point2> outline = girdle_outline(centre).points;
        const std::vector<Point2> line = halo_line(centre, halo_of(1.0)).points;
        ASSERT_GE(line.size(), 3U);
        // A cabochon's line stands out by its chords' sagitta more.
        const double more = family(facts.cut) == CutFamily::Cabochon ? kArcRoom : 0.0;
        for (std::size_t index = 0; index < line.size(); ++index) {
            const Point2& from = line[index];
            const Point2& to = line[(index + 1) % line.size()];
            for (const double share : {0.0, 0.25, 0.5, 0.75}) {
                const double off = distance_to(outline, from.x + (share * (to.x - from.x)),
                                               from.y + (share * (to.y - from.y)));
                EXPECT_GE(off, reach - kTolerance);
                EXPECT_LE(off, reach + more + kArcRoom);
            }
        }
        EXPECT_FALSE(crosses_itself(line));
        // It starts on the +x axis and runs counter-clockwise.
        EXPECT_NEAR(line.front().y, 0.0, kTolerance);
        EXPECT_GT(line.front().x, 0.0);
        double area = 0.0;
        for (std::size_t index = 0; index < line.size(); ++index) {
            const Point2& to = line[(index + 1) % line.size()];
            area += (line[index].x * to.y) - (to.x * line[index].y);
        }
        EXPECT_GT(area, 0.0);
    }
}

TEST(HaloLine, AHeartsLineDoesNotCrossItselfInItsCleftAtAnySize) {
    // Arcs drawn as chords outside the circle put the kept points of each
    // arm a little past the cusp: cut back alone, the arms swapped over in
    // a bow-tie well under a micron deep.
    struct Case {
        double centre;
        double stone;
        double gap;
    };
    for (const Case& given : {Case{.centre = 1.5, .stone = 0.5, .gap = 0.15},
                              Case{.centre = 6.0, .stone = 1.0, .gap = 0.0},
                              Case{.centre = 6.0, .stone = 3.0, .gap = 0.15},
                              Case{.centre = 3.0, .stone = 5.0, .gap = 0.15}}) {
        SCOPED_TRACE(given.centre);
        SCOPED_TRACE(given.stone);
        const Gem centre = centre_stone(Cut::Heart, given.centre);
        EXPECT_FALSE(crosses_itself(halo_line(centre, halo_of(given.stone, given.gap)).points));
    }
}

TEST(HaloStations, ProngsAllButTouchBothNeighboursAndCutNoStone) {
    for (const CutFacts& facts : kCuts) {
        SCOPED_TRACE(facts.key);
        const Gem centre = centre_stone(facts.cut, 6.0);
        const Gem probe = centre_stone(Cut::RoundBrilliant, 1.0);
        const ProngSpec spec = ProngSpec::standard(probe);
        const HaloLayout layout = halo_stations(centre, halo_of(1.0), spec).value();
        const double clear = reach_of(1.0) + (spec.values().wire.value() / 2.0) + kProngClearance;
        const std::vector<Point2> outline = girdle_outline(centre).points;
        ASSERT_EQ(layout.prongs.size(), layout.stones.size());
        for (std::size_t index = 0; index < layout.prongs.size(); ++index) {
            const Point3& seat = layout.prongs[index].seat;
            const Point3& here = layout.stones[index].frame().origin();
            const Point3& next = layout.stones[(index + 1) % layout.stones.size()].frame().origin();
            // Between two stones whose girdles are 0.15 mm apart, under the
            // wire, the prong stands 5 µm off both.
            EXPECT_NEAR(distance(seat, here), clear, kTolerance);
            EXPECT_NEAR(distance(seat, next), clear, kTolerance);
            for (const Gem& stone : layout.stones) {
                EXPECT_GE(distance(seat, stone.frame().origin()), clear - kTolerance);
            }
            EXPECT_GE(distance_to(outline, seat.x, seat.y),
                      (spec.values().wire.value() / 2.0) - kTolerance);
        }
    }
}

TEST(HaloStations, RefusesStonesFurtherApartThanASharedProngSpans) {
    // 1 mm stones 0.8 mm apart about a 1.5 mm centre: six fit, but no
    // 0.6 mm prong between two of them touches both. Laid out regardless,
    // each prong stood at a chord's middle, holding nothing.
    const Gem centre = centre_stone(Cut::RoundBrilliant, 1.5);
    const auto layout = halo_stations(centre, halo_of(1.0, 0.8),
                                      ProngSpec::standard(centre_stone(Cut::RoundBrilliant, 1.0)));
    ASSERT_FALSE(layout.has_value());
    EXPECT_EQ(layout.error(), SettingError::GapTooWide);
    // A wire thick enough to span the gap holds them.
    const auto thick =
        ProngSpec::standard(centre_stone(Cut::RoundBrilliant, 1.0), Millimetres{2.0});
    ASSERT_TRUE(thick.has_value());
    const auto held = halo_stations(centre, halo_of(1.0, 0.8), *thick);
    ASSERT_TRUE(held.has_value());
    EXPECT_EQ(held->prongs.size(), 6U);
}

TEST(HaloStations, TheRailRunsThroughEveryProngBelowEveryStone) {
    const Gem centre = centre_stone(Cut::RoundBrilliant, 1.5);
    const Gem probe = centre_stone(Cut::RoundBrilliant, 0.8);
    const ProngSpec spec = ProngSpec::standard(probe);
    const HaloLayout layout = halo_stations(centre, halo_of(0.8, 0.15, 0.4), spec).value();
    const double rail_z = layout.rail_frame.origin().z;
    const double half_wire = layout.rail_wire.value() / 2.0;
    EXPECT_DOUBLE_EQ(layout.rail_wire.value(), standard_gallery(spec).wire.value());
    double lowest = std::numeric_limits<double>::infinity();
    for (const Gem& stone : layout.stones) {
        EXPECT_NEAR(stone.frame().origin().z, -0.4, kTolerance);
        for (const Point3& point : facets(stone).positions) {
            lowest = std::min(lowest, point.z);
        }
    }
    EXPECT_LE(rail_z + half_wire, lowest + kTolerance);
    for (std::size_t index = 0; index < layout.prongs.size(); ++index) {
        const ProngPlacement& prong = layout.prongs[index];
        EXPECT_NEAR(prong.seat.x, layout.rail.points[index].x, kTolerance);
        EXPECT_NEAR(prong.seat.y, layout.rail.points[index].y, kTolerance);
        EXPECT_NEAR(prong.foot.z, rail_z - (2.0 * half_wire), kTolerance);
        EXPECT_NEAR(prong.seat.z, -0.4, kTolerance);
        EXPECT_GT(prong.tip.z, 0.0);
    }
}

TEST(HaloStations, FollowTheCentresFrame) {
    const Frame tilted = Frame::make({.x = 3.0, .y = -2.0, .z = 5.0},
                                     {.x = 0.0, .y = 1.0, .z = 1.0}, {.x = 1.0, .y = 0.0, .z = 0.0})
                             .value();
    const Gem flat = centre_stone(Cut::Pear, 6.0);
    const Gem turned = centre_stone(Cut::Pear, 6.0, tilted);
    const HaloSpec halo = halo_of(1.0, 0.15, 0.3);
    const HaloLayout made = layout_of(flat, halo);
    const HaloLayout moved = layout_of(turned, halo);
    ASSERT_EQ(made.stones.size(), moved.stones.size());
    for (std::size_t index = 0; index < made.stones.size(); ++index) {
        const Point3& local = made.stones[index].frame().origin();
        const Point3 expected = tilted.place(local);
        const Point3& got = moved.stones[index].frame().origin();
        EXPECT_NEAR(distance(got, expected), 0.0, kTolerance);
        const Vector3& z = moved.stones[index].frame().z();
        EXPECT_NEAR(z.x, tilted.z().x, kTolerance);
        EXPECT_NEAR(z.y, tilted.z().y, kTolerance);
        EXPECT_NEAR(z.z, tilted.z().z, kTolerance);
        EXPECT_EQ(moved.stones[index].material(), turned.material());
    }
}

TEST(HaloStations, AFewStonesTooManyForTheCentreAreNone) {
    // Two 5 mm stones touching each other and a 0.5 mm centre fit; a third
    // does not.
    const Gem centre = centre_stone(Cut::RoundBrilliant, 0.5);
    const HaloLayout layout = layout_of(centre, halo_of(5.0, 0.0));
    EXPECT_TRUE(layout.stones.empty());
    EXPECT_TRUE(layout.prongs.empty());
    EXPECT_TRUE(layout.rail.points.empty());
}

}  // namespace
}  // namespace lilivy::core
