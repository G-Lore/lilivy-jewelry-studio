// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/pave.hpp"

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
#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-9;

PaveSpec spec_of(double stone, double gap, double margin) {
    return PaveSpec::make({.stone = Millimetres{stone},
                           .gap = Millimetres{gap},
                           .margin = Millimetres{margin},
                           .bead = Millimetres{0.4},
                           .depth = Millimetres{0.2}})
        .value();
}

double distance(const Point2& from, const Point2& to) {
    return std::hypot(to.x - from.x, to.y - from.y);
}

/// How far `point` is from the nearest side of `outline`.
double to_edge(const Outline& outline, const Point2& point) {
    double nearest = std::numeric_limits<double>::infinity();
    const std::size_t count = outline.points.size();
    for (std::size_t index = 0; index < count; ++index) {
        const Point2& a = outline.points[index];
        const Point2& b = outline.points[(index + 1) % count];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double share = std::clamp(
            (((point.x - a.x) * dx) + ((point.y - a.y) * dy)) / ((dx * dx) + (dy * dy)), 0.0, 1.0);
        nearest =
            std::min(nearest, distance(point, {.x = a.x + (share * dx), .y = a.y + (share * dy)}));
    }
    return nearest;
}

/// The least distance between two of `points`.
double closest_pair(const std::vector<Point2>& points) {
    double least = std::numeric_limits<double>::infinity();
    for (std::size_t first = 0; first < points.size(); ++first) {
        for (std::size_t second = first + 1; second < points.size(); ++second) {
            least = std::min(least, distance(points[first], points[second]));
        }
    }
    return least;
}

Outline square(double side) {
    return {.points = {{.x = 0.0, .y = 0.0},
                       {.x = side, .y = 0.0},
                       {.x = side, .y = side},
                       {.x = 0.0, .y = side}}};
}

Outline circle(double radius, std::size_t count) {
    Outline outline;
    for (std::size_t index = 0; index < count; ++index) {
        const double angle =
            2.0 * std::numbers::pi * static_cast<double>(index) / static_cast<double>(count);
        outline.points.push_back({.x = radius * std::cos(angle), .y = radius * std::sin(angle)});
    }
    return outline;
}

/// A frame at `at`, its z along `normal`.
Frame frame_at(const Point3& at, const Vector3& normal = {.x = 0.0, .y = 0.0, .z = 1.0}) {
    return Frame::make(at, normal, {.x = 0.0, .y = 1.0, .z = 0.0}).value();
}

// Every value is checked against its range, bounds included.
TEST(PaveSpec, RefusesValuesOutOfRange) {
    const PaveValues good{.stone = Millimetres{1.0},
                          .gap = Millimetres{0.15},
                          .margin = Millimetres{0.15},
                          .bead = Millimetres{0.4},
                          .depth = Millimetres{0.2}};
    EXPECT_TRUE(PaveSpec::make(good).has_value());
    PaveValues bounds = good;
    bounds.stone = Millimetres{PaveSpec::kStoneMinimum};
    bounds.gap = Millimetres{0.0};
    bounds.margin = Millimetres{PaveSpec::kMarginMaximum};
    bounds.bead = Millimetres{PaveSpec::kBeadMaximum};
    bounds.depth = Millimetres{0.0};
    EXPECT_TRUE(PaveSpec::make(bounds).has_value());

    PaveValues small = good;
    small.stone = Millimetres{0.49};
    EXPECT_EQ(PaveSpec::make(small).error(), SettingError::OutOfRange);
    PaveValues wide = good;
    wide.gap = Millimetres{2.01};
    EXPECT_EQ(PaveSpec::make(wide).error(), SettingError::OutOfRange);
    PaveValues bead = good;
    bead.bead = Millimetres{0.1};
    EXPECT_EQ(PaveSpec::make(bead).error(), SettingError::OutOfRange);
    PaveValues raised = good;
    raised.depth = Millimetres{-0.1};
    EXPECT_EQ(PaveSpec::make(raised).error(), SettingError::OutOfRange);
    // Past each upper bound: a stone's circle wider than any stone of the
    // longest length fits in, and the margin, the bead and the depth.
    bounds.stone = Millimetres{PaveSpec::kCircleMaximum};
    EXPECT_TRUE(PaveSpec::make(bounds).has_value());
    PaveValues large = good;
    large.stone = Millimetres{PaveSpec::kCircleMaximum + 0.01};
    EXPECT_EQ(PaveSpec::make(large).error(), SettingError::OutOfRange);
    PaveValues far = good;
    far.margin = Millimetres{PaveSpec::kMarginMaximum + 0.01};
    EXPECT_EQ(PaveSpec::make(far).error(), SettingError::OutOfRange);
    PaveValues big_bead = good;
    big_bead.bead = Millimetres{PaveSpec::kBeadMaximum + 0.01};
    EXPECT_EQ(PaveSpec::make(big_bead).error(), SettingError::OutOfRange);
    PaveValues deep = good;
    deep.depth = Millimetres{PaveSpec::kDepthMaximum + 0.01};
    EXPECT_EQ(PaveSpec::make(deep).error(), SettingError::OutOfRange);
    PaveValues nan = good;
    nan.margin = Millimetres{std::numeric_limits<double>::quiet_NaN()};
    EXPECT_EQ(PaveSpec::make(nan).error(), SettingError::NotFinite);
}

// A 1 mm round brilliant's pavé: spaced as the circle its girdle polygon
// fits in, a hair over 1 mm; the gap kept from the edge too; the table
// level with the surface; and a bead that reaches over the three girdles
// about it by a twentieth of a stone.
TEST(PaveSpec, StandardFollowsTheStone) {
    const Gem stone = Gem::make(Cut::RoundBrilliant, GemSize::diameter(Millimetres{1.0}).value(),
                                GemMaterial::Diamond, Frame::world())
                          .value();
    const PaveSpec spec = PaveSpec::standard(stone, Millimetres{0.15}).value();
    const PaveValues& values = spec.values();
    // Tangent to the circle at 64 places: its corners 1/cos(π/64) out.
    EXPECT_NEAR(values.stone.value(), 1.0 / std::cos(std::numbers::pi / 64.0), 1e-9);
    EXPECT_NEAR(values.margin.value(), 0.15, kTolerance);
    EXPECT_NEAR(spec.pitch().value(), values.stone.value() + 0.15, kTolerance);
    // The stone's top: its crown and half its girdle above the girdle's centre.
    const Polyhedron faceted = facets(stone);
    double top = 0.0;
    for (const Point3& point : faceted.positions) {
        top = std::max(top, point.z);
    }
    EXPECT_NEAR(values.depth.value(), top, kTolerance);
    const double centroid = spec.pitch().value() / std::numbers::sqrt3;
    const double radius = values.stone.value() / 2.0;
    EXPECT_NEAR(values.bead.value() / 2.0, centroid - radius + (0.05 * values.stone.value()),
                kTolerance);

    EXPECT_FALSE(PaveSpec::standard(stone, Millimetres{-0.1}).has_value());
}

// The range is the size typed: a 5 mm round, whose circle is a hair over
// 5 mm, and a 5 mm princess, whose circle is its diagonal, are in it; a
// round a hundredth longer is not.
TEST(PaveSpec, StandardRangesTheSizeTyped) {
    const auto stone_of = [](Cut cut, double size) {
        return Gem::make(cut, GemSize::diameter(Millimetres{size}).value(), GemMaterial::Diamond,
                         Frame::world())
            .value();
    };
    const auto round = PaveSpec::standard(stone_of(Cut::RoundBrilliant, PaveSpec::kStoneMaximum),
                                          Millimetres{0.15});
    ASSERT_TRUE(round.has_value());
    EXPECT_GT(round->values().stone.value(), PaveSpec::kStoneMaximum);
    const auto princess =
        PaveSpec::standard(stone_of(Cut::Princess, PaveSpec::kStoneMaximum), Millimetres{0.15});
    ASSERT_TRUE(princess.has_value());
    EXPECT_NEAR(princess->values().stone.value(), PaveSpec::kCircleMaximum, kTolerance);
    EXPECT_TRUE(PaveSpec::standard(stone_of(Cut::RoundBrilliant, PaveSpec::kStoneMinimum),
                                   Millimetres{0.15})
                    .has_value());
    EXPECT_EQ(PaveSpec::standard(stone_of(Cut::RoundBrilliant, PaveSpec::kStoneMaximum + 0.01),
                                 Millimetres{0.15})
                  .error(),
              SettingError::OutOfRange);
}

// In a 10 mm square, 1 mm stones 0.2 mm apart and 0.3 mm from the edge:
// 9 rows 1.039 mm apart fit the 8.4 mm left between the insets, 8 stones
// in a row that starts at the edge and 7 in one moved half a pitch along,
// 68 in all. Every centre is inside by half a stone and the margin, and
// every two a pitch apart at least.
TEST(PavePoints, PacksASquare) {
    const Outline region = square(10.0);
    const PaveSpec spec = spec_of(1.0, 0.2, 0.3);
    const std::vector<Point2> points = pave_points(region, spec);
    ASSERT_EQ(points.size(), 68U);
    for (const Point2& point : points) {
        EXPECT_GE(to_edge(region, point), 0.8 - 1e-6);
        EXPECT_GT(point.x, 0.0);
        EXPECT_LT(point.x, 10.0);
        EXPECT_GT(point.y, 0.0);
        EXPECT_LT(point.y, 10.0);
    }
    EXPECT_GE(closest_pair(points), 1.2 - kTolerance);
    // In rows from the lowest y up, each from the lowest x.
    for (std::size_t index = 1; index < points.size(); ++index) {
        const Point2& before = points[index - 1];
        const Point2& point = points[index];
        EXPECT_TRUE(point.y > before.y + kTolerance ||
                    (std::abs(point.y - before.y) < kTolerance && point.x > before.x));
    }
}

// In a circle of 5 mm radius, the same stones: every centre within a
// radius less the inset, a pitch apart at least. Any placing of the
// lattice puts every point of the plane within its covering radius (a
// pitch over √3) of one of its places, and each place has a cell of
// its own of the lattice's density: so the inner circle less that
// radius is covered by the cells of the places it takes, and their cells
// lie within the inner circle and that radius more.
// Wound the other way round, the circle takes the same places.
TEST(PavePoints, PacksACircleEitherWay) {
    const Outline region = circle(5.0, 360);
    const PaveSpec spec = spec_of(1.0, 0.2, 0.3);
    const std::vector<Point2> points = pave_points(region, spec);
    // Inscribed in the circle, the 360-gon's sides come in by under 0.4 µm.
    const double inner = 5.0 - 0.8;
    const double cell = 1.2 * 1.2 * std::numbers::sqrt3 / 2.0;
    const double covering = 1.2 / std::numbers::sqrt3;
    const double inside = inner - 4e-4 - covering;
    const double least = std::numbers::pi * inside * inside / cell;
    const double most = std::numbers::pi * (inner + covering) * (inner + covering) / cell;
    EXPECT_GE(static_cast<double>(points.size()), least);
    EXPECT_LE(static_cast<double>(points.size()), most);
    for (const Point2& point : points) {
        EXPECT_LE(std::hypot(point.x, point.y), inner + 1e-6);
    }
    EXPECT_GE(closest_pair(points), 1.2 - kTolerance);

    Outline reversed = region;
    std::ranges::reverse(reversed.points);
    const std::vector<Point2> again = pave_points(reversed, spec);
    ASSERT_EQ(again.size(), points.size());
    for (std::size_t index = 0; index < points.size(); ++index) {
        EXPECT_NEAR(again[index].x, points[index].x, kTolerance);
        EXPECT_NEAR(again[index].y, points[index].y, kTolerance);
    }
}

// Two stones fit a region a stone and a gap wide, the margins aside, and
// none goes in a notch narrower than a stone: a U whose arms are 2.6 mm
// wide and whose notch is 0.8 mm.
TEST(PavePoints, KeepsOutOfANotch) {
    const PaveSpec spec = spec_of(1.0, 0.15, 0.15);
    const std::vector<Point2> pair = pave_points({.points = {{.x = -1.3, .y = -0.8},
                                                             {.x = 1.3, .y = -0.8},
                                                             {.x = 1.3, .y = 0.8},
                                                             {.x = -1.3, .y = 0.8}}},
                                                 spec);
    ASSERT_EQ(pair.size(), 2U);
    EXPECT_NEAR(distance(pair[0], pair[1]), 1.15, kTolerance);
    EXPECT_NEAR(pair[0].y, pair[1].y, kTolerance);

    const Outline u{.points = {{.x = 0.0, .y = 0.0},
                               {.x = 6.0, .y = 0.0},
                               {.x = 6.0, .y = 6.0},
                               {.x = 3.4, .y = 6.0},
                               {.x = 3.4, .y = 1.6},
                               {.x = 2.6, .y = 1.6},
                               {.x = 2.6, .y = 6.0},
                               {.x = 0.0, .y = 6.0}}};
    const std::vector<Point2> points = pave_points(u, spec);
    EXPECT_FALSE(points.empty());
    for (const Point2& point : points) {
        EXPECT_GE(to_edge(u, point), 0.65 - 1e-6);
        EXPECT_FALSE(point.x > 2.6 && point.x < 3.4 && point.y > 1.6);
    }
}

// Too few points, a point not finite, and a region narrower than a stone
// and its margins take no stone.
TEST(PavePoints, TakesNoneWhereNoneFits) {
    const PaveSpec spec = spec_of(1.0, 0.2, 0.3);
    EXPECT_TRUE(
        pave_points({.points = {{.x = 0.0, .y = 0.0}, {.x = 1.0, .y = 0.0}}}, spec).empty());
    Outline broken = square(10.0);
    broken.points[1].x = std::numeric_limits<double>::infinity();
    EXPECT_TRUE(pave_points(broken, spec).empty());
    EXPECT_TRUE(pave_points(square(1.5), spec).empty());
}

// In order, a stone is dropped when its girdle comes nearer than the gap
// to one kept before it: 1 mm stones 0.2 mm apart in a row at 0, 1.1, 2.4
// and 3.5 mm keep the first and the third. A stone whose centre is nearer
// than a stone to a kept one overlaps it, whatever its tilt; one a pitch
// away is kept whatever its tilt; and one 1.15 mm away, under the pitch,
// keeps the gap only if it is turned so that its girdle stands clear.
TEST(DropCrowded, KeepsTheGapInOrder) {
    const Millimetres stone{1.0};
    const Millimetres gap{0.2};
    const std::vector<Frame> row{
        frame_at({.x = 0.0, .y = 0.0, .z = 0.0}), frame_at({.x = 1.1, .y = 0.0, .z = 0.0}),
        frame_at({.x = 2.4, .y = 0.0, .z = 0.0}), frame_at({.x = 3.5, .y = 0.0, .z = 0.0})};
    EXPECT_EQ(drop_crowded(row, stone, gap), (std::vector<std::size_t>{0, 2}));

    const Vector3 along_x{.x = 1.0, .y = 0.0, .z = 0.0};
    const std::vector<Frame> tilted{frame_at({.x = 0.0, .y = 0.0, .z = 0.0}),
                                    frame_at({.x = 0.9, .y = 0.0, .z = 0.0}, along_x),
                                    frame_at({.x = 1.15, .y = 0.0, .z = 0.0}),
                                    frame_at({.x = -1.15, .y = 0.0, .z = 0.0}, along_x),
                                    frame_at({.x = 0.0, .y = 1.2, .z = 0.0}, along_x)};
    // The second overlaps the first; the third is flat beside it, 0.15 mm
    // off; the fourth stands on edge, its girdle 0.75 mm off the first's;
    // the fifth a pitch away.
    EXPECT_EQ(drop_crowded(tilted, stone, gap), (std::vector<std::size_t>{0, 3, 4}));

    EXPECT_TRUE(drop_crowded(row, Millimetres{0.0}, gap).empty());
    EXPECT_TRUE(drop_crowded(row, stone, Millimetres{-0.1}).empty());
}

// The least gap among stones is between their girdle circles: two flat
// side by side 1.3 mm apart leave 0.3 mm; one on edge beside a flat one
// stands further off than its centre less a stone.
TEST(LeastGap, MeasuresTheGirdles) {
    const Millimetres stone{1.0};
    const std::vector<Frame> flat{frame_at({.x = 0.0, .y = 0.0, .z = 0.0}),
                                  frame_at({.x = 1.3, .y = 0.0, .z = 0.0}),
                                  frame_at({.x = 5.0, .y = 0.0, .z = 0.0})};
    EXPECT_NEAR(least_gap(flat, stone).value(), 0.3, kTolerance);

    const std::vector<Frame> on_edge{
        frame_at({.x = 0.0, .y = 0.0, .z = 0.0}),
        frame_at({.x = 1.3, .y = 0.0, .z = 0.0}, {.x = 1.0, .y = 0.0, .z = 0.0})};
    // Its nearest points are level with the flat girdle, 0.5 mm either
    // side of the x axis: their distance from the origin less a radius.
    EXPECT_NEAR(least_gap(on_edge, stone).value(), std::hypot(1.3, 0.5) - 0.5, 1e-6);
    EXPECT_TRUE(std::isinf(least_gap(std::vector<Frame>{flat.front()}, stone).value()));
}

// A hexagonal patch of 7, a centre and 6 about it, takes 12 beads: the 6
// triangles' centroids, and one outside each of the rim's 6 sides, where
// a triangle with a seventh stone there would have its centroid. Each is
// a pitch over √3 from the stones nearest it.
TEST(BeadPoints, FillsAHexPatch) {
    const PaveSpec spec = spec_of(1.0, 0.15, 0.15);
    const double pitch = 1.15;
    std::vector<Point2> stones{{.x = 0.0, .y = 0.0}};
    for (int index = 0; index < 6; ++index) {
        const double angle = std::numbers::pi / 3.0 * index;
        stones.push_back({.x = pitch * std::cos(angle), .y = pitch * std::sin(angle)});
    }
    const std::vector<Point2> beads = bead_points(stones, spec);
    ASSERT_EQ(beads.size(), 12U);
    const double off = pitch / std::numbers::sqrt3;
    for (std::size_t index = 0; index < beads.size(); ++index) {
        const double from_middle = std::hypot(beads[index].x, beads[index].y);
        // Centroids first, then the rim's.
        EXPECT_NEAR(from_middle, index < 6 ? off : 2.0 * off, kTolerance);
        double nearest = std::numeric_limits<double>::infinity();
        for (const Point2& stone : stones) {
            nearest = std::min(nearest, distance(stone, beads[index]));
        }
        EXPECT_NEAR(nearest, off, kTolerance);
    }
    EXPECT_GE(closest_pair(beads), off - kTolerance);
}

// Two neighbours take a bead on each side, the left first; a lone stone,
// or two that are no neighbours, take none.
TEST(BeadPoints, TakesBothSidesOfAPair) {
    const PaveSpec spec = spec_of(1.0, 0.15, 0.15);
    const std::vector<Point2> pair{{.x = 0.0, .y = 0.0}, {.x = 1.15, .y = 0.0}};
    const std::vector<Point2> beads = bead_points(pair, spec);
    ASSERT_EQ(beads.size(), 2U);
    const double out = 1.15 * std::numbers::sqrt3 / 6.0;
    EXPECT_NEAR(beads[0].x, 0.575, kTolerance);
    EXPECT_NEAR(beads[0].y, out, kTolerance);
    EXPECT_NEAR(beads[1].y, -out, kTolerance);
    EXPECT_TRUE(bead_points(std::vector<Point2>{{.x = 0.0, .y = 0.0}}, spec).empty());
    EXPECT_TRUE(
        bead_points(std::vector<Point2>{{.x = 0.0, .y = 0.0}, {.x = 2.0, .y = 0.0}}, spec).empty());
}

}  // namespace
}  // namespace lilivy::core
