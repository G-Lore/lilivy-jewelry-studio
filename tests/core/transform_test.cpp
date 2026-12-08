// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/transform.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <expected>
#include <limits>

#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/vec.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-12;

void expect_point(const Point3& actual, double x, double y, double z) {
    EXPECT_NEAR(actual.x, x, kTolerance);
    EXPECT_NEAR(actual.y, y, kTolerance);
    EXPECT_NEAR(actual.z, z, kTolerance);
}

Transform made(const std::expected<Transform, TransformError>& transform) {
    if (!transform) {
        ADD_FAILURE() << "a transform was refused";
        return Transform::identity();
    }
    return *transform;
}

TEST(Transform, IdentityMovesNothing) {
    expect_point(Transform::identity().apply(Point3{.x = 1.0, .y = -2.0, .z = 3.0}), 1.0, -2.0,
                 3.0);
    EXPECT_DOUBLE_EQ(Transform::identity().scale_factor(), 1.0);
}

TEST(Transform, TranslationMovesPointsButNotVectors) {
    const Transform move = made(Transform::translation({.x = 1.0, .y = 2.0, .z = -3.0}));
    expect_point(move.apply(Point3{.x = 1.0, .y = 1.0, .z = 1.0}), 2.0, 3.0, -2.0);
    const Vector3 turned = move.apply(Vector3{.x = 1.0, .y = 0.0, .z = 0.0});
    EXPECT_NEAR(turned.x, 1.0, kTolerance);
    EXPECT_NEAR(turned.y, 0.0, kTolerance);
    EXPECT_NEAR(turned.z, 0.0, kTolerance);
}

// A quarter turn about the vertical line through (1, 0, 0), by the
// right-hand rule: +X of that line goes to +Y of it.
TEST(Transform, RotationTurnsAboutALineThroughAPoint) {
    const Transform turn = made(Transform::rotation({.x = 1.0, .y = 0.0, .z = 0.0},
                                                    {.x = 0.0, .y = 0.0, .z = 5.0}, Degrees{90.0}));
    expect_point(turn.apply(Point3{.x = 2.0, .y = 0.0, .z = 7.0}), 1.0, 1.0, 7.0);
    expect_point(turn.apply(Point3{.x = 1.0, .y = 1.0, .z = 0.0}), 0.0, 0.0, 0.0);
    expect_point(turn.apply(Point3{.x = 1.0, .y = 0.0, .z = 0.0}), 1.0, 0.0, 0.0);
    EXPECT_DOUBLE_EQ(turn.scale_factor(), 1.0);
}

// A third of a turn about the diagonal (1, 1, 1) takes each axis to the
// next: X to Y, Y to Z, Z to X.
TEST(Transform, RotationAboutTheDiagonalCyclesTheAxes) {
    const Transform turn = made(Transform::rotation(
        {.x = 0.0, .y = 0.0, .z = 0.0}, {.x = 1.0, .y = 1.0, .z = 1.0}, Degrees{120.0}));
    expect_point(turn.apply(Point3{.x = 1.0, .y = 0.0, .z = 0.0}), 0.0, 1.0, 0.0);
    expect_point(turn.apply(Point3{.x = 0.0, .y = 1.0, .z = 0.0}), 0.0, 0.0, 1.0);
    expect_point(turn.apply(Point3{.x = 0.0, .y = 0.0, .z = 1.0}), 1.0, 0.0, 0.0);
}

TEST(Transform, ScaleKeepsItsCentre) {
    const Transform grow = made(Transform::scale({.x = 1.0, .y = 1.0, .z = 1.0}, 2.0));
    expect_point(grow.apply(Point3{.x = 2.0, .y = 1.0, .z = 0.0}), 3.0, 1.0, -1.0);
    expect_point(grow.apply(Point3{.x = 1.0, .y = 1.0, .z = 1.0}), 1.0, 1.0, 1.0);
    EXPECT_DOUBLE_EQ(grow.scale_factor(), 2.0);
}

// Composed, the first applies first: a move along X, then a quarter turn
// about Z through the origin, takes (1, 0, 0) to (2, 0, 0) and then to
// (0, 2, 0); the other order to (0, 1, 0) and then (1, 1, 0).
TEST(Transform, CompositionAppliesTheFirstFirst) {
    const Transform move = made(Transform::translation({.x = 1.0, .y = 0.0, .z = 0.0}));
    const Transform turn = made(Transform::rotation({.x = 0.0, .y = 0.0, .z = 0.0},
                                                    {.x = 0.0, .y = 0.0, .z = 1.0}, Degrees{90.0}));
    const Point3 start{.x = 1.0, .y = 0.0, .z = 0.0};
    expect_point(made(Transform::compose(move, turn)).apply(start), 0.0, 2.0, 0.0);
    expect_point(made(Transform::compose(turn, move)).apply(start), 1.0, 1.0, 0.0);

    const Transform grow = made(Transform::scale({.x = 0.0, .y = 0.0, .z = 0.0}, 3.0));
    EXPECT_DOUBLE_EQ(made(Transform::compose(grow, grow)).scale_factor(), 9.0);
}

// The matrix a view draws with puts a point where `apply` does.
TEST(Transform, MatrixMapsPointsAsApplyDoes) {
    const Transform move = made(Transform::translation({.x = 4.0, .y = -1.0, .z = 2.0}));
    const Transform turn = made(Transform::rotation({.x = 1.0, .y = 2.0, .z = 3.0},
                                                    {.x = 1.0, .y = 1.0, .z = 0.0}, Degrees{30.0}));
    const Transform grow = made(Transform::scale({.x = -1.0, .y = 0.0, .z = 2.0}, 1.5));
    const Transform all = made(Transform::compose(made(Transform::compose(move, turn)), grow));
    const Point3 point{.x = 3.0, .y = -2.0, .z = 5.0};
    const Point3 expected = all.apply(point);
    const Vec3 drawn = transform_point(all.to_matrix(), {.x = 3.0F, .y = -2.0F, .z = 5.0F});
    constexpr float kSingle = 1e-4F;
    EXPECT_NEAR(drawn.x, expected.x, kSingle);
    EXPECT_NEAR(drawn.y, expected.y, kSingle);
    EXPECT_NEAR(drawn.z, expected.z, kSingle);
    const Mat4 matrix = all.to_matrix();
    EXPECT_FLOAT_EQ(matrix.at(3, 0), 0.0F);
    EXPECT_FLOAT_EQ(matrix.at(3, 3), 1.0F);
}

TEST(Transform, RefusesWhatIsNotASimilarity) {
    const Point3 origin{.x = 0.0, .y = 0.0, .z = 0.0};
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    EXPECT_EQ(Transform::scale(origin, 0.0).error(), TransformError::ScaleNotPositive);
    EXPECT_EQ(Transform::scale(origin, -2.0).error(), TransformError::ScaleNotPositive);
    EXPECT_EQ(Transform::scale(origin, nan).error(), TransformError::NotFinite);
    EXPECT_EQ(Transform::scale({.x = infinity, .y = 0.0, .z = 0.0}, 2.0).error(),
              TransformError::NotFinite);
    EXPECT_EQ(Transform::translation({.x = 0.0, .y = nan, .z = 0.0}).error(),
              TransformError::NotFinite);
    EXPECT_EQ(Transform::rotation(origin, {.x = 0.0, .y = 0.0, .z = 0.0}, Degrees{10.0}).error(),
              TransformError::NoAxis);
    EXPECT_EQ(
        Transform::rotation(origin, {.x = 0.0, .y = 0.0, .z = 1.0}, Degrees{infinity}).error(),
        TransformError::NotFinite);

    const Transform huge = made(Transform::scale(origin, 1e200));
    EXPECT_EQ(Transform::compose(huge, huge).error(), TransformError::NotFinite);
}

}  // namespace
}  // namespace lilivy::core
