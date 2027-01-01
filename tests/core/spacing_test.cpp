// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/spacing.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-6;
constexpr Millimetres kStone{1.5};
constexpr Millimetres kGap{0.3};
constexpr double kPitch = 1.8;  // kStone + kGap.

double distance(const Point3& from, const Point3& to) {
    return std::hypot(to.x - from.x, to.y - from.y, to.z - from.z);
}

/// `count` points along the arc of `radius` about the origin in the XY
/// plane, from angle 0 to `angle` radians, both ends included.
std::vector<Point3> arc(double radius, double angle, std::size_t count) {
    std::vector<Point3> points;
    points.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const double at = angle * static_cast<double>(index) / static_cast<double>(count - 1);
        points.push_back({.x = radius * std::cos(at), .y = radius * std::sin(at), .z = 0.0});
    }
    return points;
}

/// `count` points round the circle of `radius` about the origin in the XY
/// plane, the first not repeated at the end.
std::vector<Point3> circle(double radius, std::size_t count) {
    std::vector<Point3> points;
    points.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const double at =
            2.0 * std::numbers::pi * static_cast<double>(index) / static_cast<double>(count);
        points.push_back({.x = radius * std::cos(at), .y = radius * std::sin(at), .z = 0.0});
    }
    return points;
}

Gem round_at(const Point3& at, double size) {
    return Gem::make(Cut::RoundBrilliant, GemSize::diameter(Millimetres{size}).value(),
                     GemMaterial::Diamond,
                     Frame::make(at, {.x = 0.0, .y = 0.0, .z = 1.0}, {.x = 1.0, .y = 0.0, .z = 0.0})
                         .value())
        .value();
}

// Along a straight line the stones start half a stone in, follow each
// other a stone and a gap apart, and stop where the next would overhang
// the end: 10 mm takes centres at 0.75, 2.55, 4.35, 6.15 and 7.95.
TEST(SpaceAlong, FillsAStraightLineFromItsStart) {
    const std::vector<Point3> line{{.x = 0.0, .y = 0.0, .z = 0.0}, {.x = 10.0, .y = 0.0, .z = 0.0}};
    const std::vector<Station> stations = space_along(line, false, kStone, kGap);
    ASSERT_EQ(stations.size(), 5U);
    for (std::size_t index = 0; index < stations.size(); ++index) {
        EXPECT_NEAR(stations[index].at.x, 0.75 + (kPitch * static_cast<double>(index)), kTolerance);
        EXPECT_NEAR(stations[index].at.y, 0.0, kTolerance);
        EXPECT_NEAR(stations[index].tangent.x, 1.0, kTolerance);
    }
}

// On a bend the spacing is a chord, not a length along the line: two
// neighbours' centres are a stone and a gap apart as the crow flies, so
// round stones keep the gap where they come nearest. Each centre lies on
// the arc, and its tangent runs along it.
TEST(SpaceAlong, SpacesAnArcByChords) {
    constexpr double kRadius = 4.0;
    const std::vector<Point3> points = arc(kRadius, std::numbers::pi, 2001);
    const std::vector<Station> stations = space_along(points, false, kStone, kGap);
    ASSERT_GE(stations.size(), 6U);
    EXPECT_NEAR(distance(points.front(), stations.front().at), kStone.value() / 2.0, kTolerance);
    for (std::size_t index = 0; index < stations.size(); ++index) {
        const Station& station = stations[index];
        EXPECT_NEAR(std::hypot(station.at.x, station.at.y), kRadius, 1e-4);
        // Across the radius: the tangent of a circle.
        EXPECT_NEAR((station.at.x * station.tangent.x) + (station.at.y * station.tangent.y), 0.0,
                    1e-2);
        EXPECT_NEAR(std::hypot(station.tangent.x, station.tangent.y, station.tangent.z), 1.0,
                    kTolerance);
        if (index > 0) {
            EXPECT_NEAR(distance(stations[index - 1].at, station.at), kPitch, kTolerance);
        }
    }
    // The last stone has half a stone of line still ahead of it; one more
    // would not.
    EXPECT_GE(distance(stations.back().at, points.back()), kStone.value() / 2.0 - kTolerance);
}

// Round a loop the gaps are evened out: every chord, the last back to the
// first included, is the same, and no shorter than a stone and a gap. The
// count is the most that fit: n stones on a circle of radius R make chords
// of 2R sin(π/n), so it is the floor of π / asin(pitch / 2R), 15 here.
TEST(SpaceAlong, EvensOutTheGapsRoundALoop) {
    constexpr double kRadius = 5.0;
    constexpr Millimetres kWide{0.5};
    constexpr double kWidePitch = 2.0;
    const std::vector<Station> stations = space_along(circle(kRadius, 3600), true, kStone, kWide);
    const auto fit = static_cast<std::size_t>(
        std::floor(std::numbers::pi / std::asin(kWidePitch / (2.0 * kRadius))));
    ASSERT_EQ(fit, 15U);
    ASSERT_EQ(stations.size(), fit);
    EXPECT_NEAR(stations.front().at.x, kRadius, kTolerance);
    EXPECT_NEAR(stations.front().at.y, 0.0, kTolerance);
    const double first = distance(stations[0].at, stations[1].at);
    EXPECT_GE(first, kWidePitch - kTolerance);
    for (std::size_t index = 0; index < stations.size(); ++index) {
        const Point3& next = stations[(index + 1) % stations.size()].at;
        EXPECT_NEAR(distance(stations[index].at, next), first, kTolerance) << index;
    }
}

// Round a loop that bends in, the last stone and the first keep the gap
// too. On this trefoil, started where a lobe curls back in, the distance
// from the last stone passes the even chord and falls back before the
// start: unchecked, 2 mm stones closed the loop 2.21 mm apart, not 2.3.
// Every chord, the closing one included, is a stone and a gap at least.
TEST(SpaceAlong, KeepsTheGapRoundALoopThatBendsIn) {
    constexpr std::size_t kSamples = 720;
    const double turn = 2.0 * std::numbers::pi * 5.0 / 24.0;
    std::vector<Point3> trefoil;
    trefoil.reserve(kSamples);
    for (std::size_t index = 0; index < kSamples; ++index) {
        const double at = turn + (2.0 * std::numbers::pi * static_cast<double>(index) /
                                  static_cast<double>(kSamples));
        const double radius = 5.0 + (3.5 * std::cos(3.0 * at));
        trefoil.push_back({.x = radius * std::cos(at), .y = radius * std::sin(at), .z = 0.0});
    }
    for (const double size : {2.0, 3.2}) {
        const Millimetres stone{size};
        const std::vector<Station> stations = space_along(trefoil, true, stone, kGap);
        ASSERT_GE(stations.size(), 2U) << size;
        for (std::size_t index = 0; index < stations.size(); ++index) {
            const Point3& next = stations[(index + 1) % stations.size()].at;
            EXPECT_GE(distance(stations[index].at, next), size + kGap.value() - 1e-9)
                << "stone " << size << ", chord " << index << " of " << stations.size();
        }
    }
}

// The search asks whether to go on, and ends once it is told not to (#133).
TEST(SpaceAlong, StopsWhenAskedTo) {
    const std::vector<Point3> loop = circle(20.0, 3600);
    int asked = 0;
    const auto at_the_third = [&asked] { return ++asked == 3; };
    EXPECT_TRUE(space_along(loop, true, kStone, kGap, at_the_third).empty());
    EXPECT_EQ(asked, 3);
    EXPECT_FALSE(space_along(loop, true, kStone, kGap).empty());
}

// A line shorter than a stone takes none, and so does a loop too small
// for two.
TEST(SpaceAlong, GivesNoneWhereNoStoneFits) {
    const std::vector<Point3> short_line{{.x = 0.0, .y = 0.0, .z = 0.0},
                                         {.x = 1.4, .y = 0.0, .z = 0.0}};
    EXPECT_TRUE(space_along(short_line, false, kStone, kGap).empty());
    EXPECT_TRUE(space_along(circle(0.5, 360), true, kStone, kGap).empty());
    EXPECT_TRUE(space_along({}, false, kStone, kGap).empty());
    // Just long enough for one stone.
    const std::vector<Point3> one{{.x = 0.0, .y = 0.0, .z = 0.0}, {.x = 1.5, .y = 0.0, .z = 0.0}};
    EXPECT_EQ(space_along(one, false, kStone, kGap).size(), 1U);
}

// A repeated point is passed over: the line spaces as it would without it.
TEST(SpaceAlong, PassesOverRepeatedPoints) {
    const std::vector<Point3> line{{.x = 0.0, .y = 0.0, .z = 0.0},
                                   {.x = 0.0, .y = 0.0, .z = 0.0},
                                   {.x = 5.0, .y = 0.0, .z = 0.0},
                                   {.x = 5.0, .y = 0.0, .z = 0.0},
                                   {.x = 10.0, .y = 0.0, .z = 0.0}};
    const std::vector<Station> stations = space_along(line, false, kStone, kGap);
    ASSERT_EQ(stations.size(), 5U);
    EXPECT_NEAR(stations[3].at.x, 6.15, kTolerance);
}

// What no row can be made of gives none.
TEST(SpaceAlong, GivesNoneForWhatIsNotAStoneOrAGap) {
    const std::vector<Point3> line{{.x = 0.0, .y = 0.0, .z = 0.0}, {.x = 10.0, .y = 0.0, .z = 0.0}};
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_TRUE(space_along(line, false, Millimetres{0.0}, kGap).empty());
    EXPECT_TRUE(space_along(line, false, Millimetres{nan}, kGap).empty());
    EXPECT_TRUE(space_along(line, false, kStone, Millimetres{-0.1}).empty());
    EXPECT_TRUE(space_along(line, false, kStone, Millimetres{nan}).empty());
    const std::vector<Point3> broken{{.x = 0.0, .y = 0.0, .z = 0.0},
                                     {.x = nan, .y = 0.0, .z = 0.0}};
    EXPECT_TRUE(space_along(broken, false, kStone, kGap).empty());
    // No gap is a gap.
    EXPECT_EQ(space_along(line, false, kStone, Millimetres{0.0}).size(), 6U);
}

// Two 2 mm round stones in one plane, centres 3 mm apart, are 1 mm apart
// at their girdles, measured on the 64 sides about each circle; turned
// round, the same.
TEST(GirdleGap, IsTheLeastDistanceBetweenTheGirdles) {
    const Gem left = round_at({.x = 0.0, .y = 0.0, .z = 0.0}, 2.0);
    const Gem right = round_at({.x = 3.0, .y = 0.0, .z = 0.0}, 2.0);
    // A side of a 64-gon about a 1 mm circle stands off it by under 0.0013.
    EXPECT_NEAR(girdle_gap(left, right).value(), 1.0, 3e-3);
    EXPECT_NEAR(girdle_gap(right, left).value(), girdle_gap(left, right).value(), kTolerance);
    // One above the other, 1 mm up and 3 mm across: the girdles' planes
    // are 1 mm apart, and their nearest edges 1 mm across.
    const Gem above = round_at({.x = 3.0, .y = 0.0, .z = 1.0}, 2.0);
    EXPECT_NEAR(girdle_gap(left, above).value(), std::numbers::sqrt2, 5e-3);
}

}  // namespace
}  // namespace lilivy::core
