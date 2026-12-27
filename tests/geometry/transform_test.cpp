// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/transform.hpp"

#include <gtest/gtest.h>

#include <expected>
#include <optional>
#include <utility>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/display.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Transform;

constexpr double kTolerance = 1e-6;

// A box 10 × 20 × 5 mm with a corner at the origin.
Shape a_box() {
    auto made = make_box(Millimetres{10.0}, Millimetres{20.0}, Millimetres{5.0});
    if (!made) {
        ADD_FAILURE() << made.error().message.text();
    }
    return *std::move(made);
}

Transform made(const std::expected<Transform, core::TransformError>& transform) {
    if (!transform) {
        ADD_FAILURE() << "a transform was refused";
        return Transform::identity();
    }
    return *transform;
}

// The bounds of `shape`'s display mesh, whose vertices lie on its faces.
core::Aabb bounds_of(const Shape& shape) {
    const auto shown = display(shape, Millimetres{0.01});
    if (!shown) {
        ADD_FAILURE() << shown.error().message.text();
        return {};
    }
    const std::optional<core::Aabb> box = core::bounds(shown->mesh);
    if (!box) {
        ADD_FAILURE() << "an empty mesh";
        return {};
    }
    return *box;
}

void expect_bounds(const core::Aabb& box, const core::Point3& min, const core::Point3& max) {
    EXPECT_NEAR(box.min.x, min.x, kTolerance);
    EXPECT_NEAR(box.min.y, min.y, kTolerance);
    EXPECT_NEAR(box.min.z, min.z, kTolerance);
    EXPECT_NEAR(box.max.x, max.x, kTolerance);
    EXPECT_NEAR(box.max.y, max.y, kTolerance);
    EXPECT_NEAR(box.max.z, max.z, kTolerance);
}

double volume_of(const Shape& shape) {
    const auto cubic = volume(shape);
    if (!cubic) {
        ADD_FAILURE() << cubic.error().message.text();
        return 0.0;
    }
    return *cubic;
}

TEST(Transform, TranslationKeepsTheVolumeAndMovesTheBounds) {
    const auto moved =
        transform(a_box(), made(Transform::translation({.x = 5.0, .y = -3.0, .z = 2.0})));
    ASSERT_TRUE(moved) << moved.error().message.text();
    EXPECT_NEAR(volume_of(*moved), 1000.0, kTolerance);
    expect_bounds(bounds_of(*moved), {.x = 5.0, .y = -3.0, .z = 2.0},
                  {.x = 15.0, .y = 17.0, .z = 7.0});
}

TEST(Transform, ScaleByTwoGivesEightTimesTheVolume) {
    const auto grown =
        transform(a_box(), made(Transform::scale({.x = 0.0, .y = 0.0, .z = 0.0}, 2.0)));
    ASSERT_TRUE(grown) << grown.error().message.text();
    EXPECT_NEAR(volume_of(*grown), 8000.0, 1e-3);
    expect_bounds(bounds_of(*grown), {.x = 0.0, .y = 0.0, .z = 0.0},
                  {.x = 20.0, .y = 40.0, .z = 10.0});
}

// A quarter turn about Z through the origin takes the corner (10, 20, 5)
// to (−20, 10, 5): the box now spans x −20…0 and y 0…10.
TEST(Transform, QuarterTurnAboutZMapsACorner) {
    const auto turned = transform(
        a_box(), made(Transform::rotation({.x = 0.0, .y = 0.0, .z = 0.0},
                                          {.x = 0.0, .y = 0.0, .z = 1.0}, core::Degrees{90.0})));
    ASSERT_TRUE(turned) << turned.error().message.text();
    EXPECT_NEAR(volume_of(*turned), 1000.0, kTolerance);
    expect_bounds(bounds_of(*turned), {.x = -20.0, .y = 0.0, .z = 0.0},
                  {.x = 0.0, .y = 10.0, .z = 5.0});
}

TEST(Transform, LeavesTheShapeGivenAsItWas) {
    const Shape box = a_box();
    ASSERT_TRUE(transform(box, made(Transform::scale({.x = 0.0, .y = 0.0, .z = 0.0}, 3.0))));
    EXPECT_NEAR(volume_of(box), 1000.0, kTolerance);
}

TEST(Transform, RefusesAResultBeyondTheModelingExtent) {
    const auto far =
        transform(a_box(), made(Transform::translation({.x = 995.0, .y = 0.0, .z = 0.0})));
    ASSERT_FALSE(far);
    EXPECT_EQ(far.error().kind, GeometryErrorKind::InvalidArgument);
    const auto huge =
        transform(a_box(), made(Transform::scale({.x = 0.0, .y = 0.0, .z = 0.0}, 1000.0)));
    ASSERT_FALSE(huge);
    EXPECT_EQ(huge.error().kind, GeometryErrorKind::InvalidArgument);
}

// A sphere centred on the extent's edge already reaches past it: it may
// come back toward 0, but not go further out.
TEST(Transform, BringsBackAShapeThatAlreadyReachesPastTheExtent) {
    const auto sphere = make_sphere({.x = 1000.0, .y = 0.0, .z = 0.0}, Millimetres{10.0});
    ASSERT_TRUE(sphere) << sphere.error().message.text();
    const auto back =
        transform(*sphere, made(Transform::translation({.x = -5.0, .y = 0.0, .z = 0.0})));
    EXPECT_TRUE(back) << back.error().message.text();
    const auto out =
        transform(*sphere, made(Transform::translation({.x = 5.0, .y = 0.0, .z = 0.0})));
    ASSERT_FALSE(out);
    EXPECT_EQ(out.error().kind, GeometryErrorKind::InvalidArgument);
}

// A document's shape carries its display mesh, which bounds it tighter
// than its geometry does (a torus about Z: 1012.06 mm against 1012.99 mm); a copy
// placed by a transform carries none. Displayed, it still comes back by
// half a millimetre.
TEST(Transform, BringsBackADisplayedShapeMeasuredAsItsCopyIs) {
    const auto torus = make_torus({.x = 1000.0, .y = 0.0, .z = 0.0}, {.x = 0.0, .y = 0.0, .z = 1.0},
                                  Millimetres{10.0}, Millimetres{2.0});
    ASSERT_TRUE(torus) << torus.error().message.text();
    ASSERT_TRUE(display(*torus, Millimetres{0.1}));  // Meshes the shape in place.
    const auto back =
        transform(*torus, made(Transform::translation({.x = -0.5, .y = 0.0, .z = 0.0})));
    EXPECT_TRUE(back) << back.error().message.text();
}

}  // namespace
}  // namespace lilivy::geometry
