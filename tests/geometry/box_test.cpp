// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/box.hpp"

#include <TopoDS_Shape.hxx>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <expected>
#include <limits>
#include <stop_token>
#include <utility>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;

constexpr double kVolumeTolerance = 1e-6;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();

// Checks that make_box refused before reading the error: .error() on an
// expected that holds a value is undefined behaviour, and would let a
// factory that wrongly accepts its input pass.
void expect_rejected(const std::expected<Shape, GeometryError>& result) {
    ASSERT_FALSE(result.has_value()) << "a box was made";
    EXPECT_EQ(result.error().kind, GeometryErrorKind::InvalidArgument)
        << result.error().message.text();
}

TEST(MakeBox, VolumeIsTheProductOfTheSides) {
    const auto box = make_box(Millimetres{10.0}, Millimetres{20.0}, Millimetres{5.0});
    ASSERT_TRUE(box.has_value()) << box.error().message.text();
    const auto cubic_millimetres = volume(*box);
    ASSERT_TRUE(cubic_millimetres.has_value()) << cubic_millimetres.error().message.text();
    EXPECT_NEAR(*cubic_millimetres, 1000.0, kVolumeTolerance);
}

TEST(MakeBox, RejectsAZeroSide) {
    expect_rejected(make_box(Millimetres{0.0}, Millimetres{20.0}, Millimetres{5.0}));
    expect_rejected(make_box(Millimetres{10.0}, Millimetres{0.0}, Millimetres{5.0}));
    expect_rejected(make_box(Millimetres{10.0}, Millimetres{20.0}, Millimetres{0.0}));
}

TEST(MakeBox, RejectsANegativeSide) {
    expect_rejected(make_box(Millimetres{-10.0}, Millimetres{20.0}, Millimetres{5.0}));
    expect_rejected(make_box(Millimetres{10.0}, Millimetres{-20.0}, Millimetres{5.0}));
    expect_rejected(make_box(Millimetres{10.0}, Millimetres{20.0}, Millimetres{-5.0}));
}

TEST(MakeBox, RejectsANonFiniteSide) {
    expect_rejected(make_box(Millimetres{kNaN}, Millimetres{20.0}, Millimetres{5.0}));
    expect_rejected(make_box(Millimetres{10.0}, Millimetres{kInfinity}, Millimetres{5.0}));
}

TEST(MakeBox, RejectsASideOutsideTheModelingRange) {
    const Millimetres too_short{std::nextafter(kModelingTolerance.value(), 0.0)};
    expect_rejected(make_box(too_short, Millimetres{20.0}, Millimetres{5.0}));
    EXPECT_TRUE(make_box(kModelingTolerance, kModelingTolerance, kModelingTolerance).has_value());
    expect_rejected(make_box(Millimetres{10.0},
                             Millimetres{std::nextafter(kModelingExtent.value(), kInfinity)},
                             Millimetres{5.0}));
    EXPECT_TRUE(make_box(kModelingExtent, kModelingExtent, kModelingExtent).has_value());
}

void expect_volume(const Shape& shape, double expected) {
    const auto cubic_millimetres = volume(shape);
    ASSERT_TRUE(cubic_millimetres.has_value()) << cubic_millimetres.error().message.text();
    EXPECT_NEAR(*cubic_millimetres, expected, kVolumeTolerance);
}

// The kernel signs a volume by orientation; a solid turned inside out still
// encloses the same space.
TEST(Volume, IgnoresTheShapeOrientation) {
    const auto box = make_box(Millimetres{10.0}, Millimetres{20.0}, Millimetres{5.0});
    ASSERT_TRUE(box.has_value()) << box.error().message.text();
    const TopoDS_Shape reversed = detail::ShapeAccess::occt(*box).Reversed();
    expect_volume(detail::ShapeAccess::wrap(reversed), 1000.0);
}

// Moving copies, so the source is still a whole Shape afterwards: using it
// must not reach a null kernel shape.
TEST(Shape, StaysValidAfterBeingMovedFrom) {
    const auto box = make_box(Millimetres{10.0}, Millimetres{20.0}, Millimetres{5.0});
    ASSERT_TRUE(box.has_value()) << box.error().message.text();
    Shape source = *box;
    const Shape target = std::move(source);
    expect_volume(target, 1000.0);
    expect_volume(source, 1000.0);
}

// One piece is one solid, pieces apart are as many, and a curve is none.
TEST(SolidCount, CountsThePieces) {
    const auto box = make_box(Millimetres{10.0}, Millimetres{20.0}, Millimetres{5.0});
    ASSERT_TRUE(box.has_value()) << box.error().message.text();
    EXPECT_EQ(solid_count(*box), 1U);

    const auto first = make_sphere({.x = 0.0, .y = 0.0, .z = 0.0}, Millimetres{1.0});
    const auto second = make_sphere({.x = 5.0, .y = 0.0, .z = 0.0}, Millimetres{1.0});
    ASSERT_TRUE(first.has_value() && second.has_value());
    const std::array apart{*first, *second};
    const auto both = boolean_union(apart);
    ASSERT_TRUE(both.has_value()) << both.error().message.text();
    EXPECT_EQ(solid_count(*both), 2U);

    const auto line = make_line({.x = 0.0, .y = 0.0, .z = 0.0}, {.x = 1.0, .y = 0.0, .z = 0.0});
    ASSERT_TRUE(line.has_value()) << line.error().message.text();
    EXPECT_EQ(solid_count(*line), 0U);
}

// A point is inside if it is in any of the solids, and not if it is on a
// face, outside them all or in a gap between two.
TEST(PointsInside, TellsInsideFromOnAndOutside) {
    const auto first = make_sphere({.x = 0.0, .y = 0.0, .z = 0.0}, Millimetres{1.0});
    const auto second = make_sphere({.x = 5.0, .y = 0.0, .z = 0.0}, Millimetres{1.0});
    ASSERT_TRUE(first.has_value() && second.has_value());
    const auto both = boolean_union(std::array{*first, *second});
    ASSERT_TRUE(both.has_value()) << both.error().message.text();
    const std::array points{
        core::Point3{.x = 0.5, .y = 0.0, .z = 0.0}, core::Point3{.x = 1.0, .y = 0.0, .z = 0.0},
        core::Point3{.x = 2.5, .y = 0.0, .z = 0.0}, core::Point3{.x = 5.0, .y = 0.5, .z = 0.0}};
    const auto inside = points_inside(*both, points);
    ASSERT_TRUE(inside.has_value()) << inside.error().message.text();
    EXPECT_EQ(*inside, (std::vector{true, false, false, true}));
    const auto none = points_inside(*both, {});
    ASSERT_TRUE(none.has_value());
    EXPECT_TRUE(none->empty());

    std::stop_source source;
    const Interrupt interrupt{source.get_token()};
    const auto asked = points_inside(*both, points, interrupt);
    ASSERT_TRUE(asked.has_value()) << asked.error().message.text();
    EXPECT_EQ(*asked, *inside);
    source.request_stop();
    const auto stopped = points_inside(*both, points, interrupt);
    ASSERT_FALSE(stopped.has_value());
    EXPECT_EQ(stopped.error().kind, GeometryErrorKind::Cancelled);
}

}  // namespace
}  // namespace lilivy::geometry
