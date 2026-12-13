// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/frame.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <expected>
#include <limits>
#include <numbers>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-12;

double dot(const Vector3& lhs, const Vector3& rhs) {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

void expect_vector(const Vector3& actual, double x, double y, double z) {
    EXPECT_NEAR(actual.x, x, kTolerance);
    EXPECT_NEAR(actual.y, y, kTolerance);
    EXPECT_NEAR(actual.z, z, kTolerance);
}

void expect_orthonormal(const Frame& frame) {
    EXPECT_NEAR(dot(frame.x(), frame.x()), 1.0, kTolerance);
    EXPECT_NEAR(dot(frame.y(), frame.y()), 1.0, kTolerance);
    EXPECT_NEAR(dot(frame.z(), frame.z()), 1.0, kTolerance);
    EXPECT_NEAR(dot(frame.x(), frame.y()), 0.0, kTolerance);
    EXPECT_NEAR(dot(frame.y(), frame.z()), 0.0, kTolerance);
    EXPECT_NEAR(dot(frame.z(), frame.x()), 0.0, kTolerance);
    // Right-handed: x × y = z.
    const Vector3& x = frame.x();
    const Vector3& y = frame.y();
    expect_vector(frame.z(), (x.y * y.z) - (x.z * y.y), (x.z * y.x) - (x.x * y.z),
                  (x.x * y.y) - (x.y * y.x));
}

constexpr Point3 kOrigin{.x = 1.0, .y = 2.0, .z = 3.0};

TEST(Frame, AxesAreUnitAndTheHintIsMadeSquareToTheNormal) {
    const auto frame = Frame::make(kOrigin, Vector3{.x = 0.0, .y = 0.0, .z = 5.0},
                                   Vector3{.x = 2.0, .y = 0.0, .z = 7.0});
    ASSERT_TRUE(frame.has_value());
    expect_orthonormal(*frame);
    expect_vector(frame->z(), 0.0, 0.0, 1.0);
    expect_vector(frame->x(), 1.0, 0.0, 0.0);  // The hint's part along z dropped.
    expect_vector(frame->y(), 0.0, 1.0, 0.0);
    EXPECT_DOUBLE_EQ(frame->origin().x, 1.0);
    EXPECT_DOUBLE_EQ(frame->origin().y, 2.0);
    EXPECT_DOUBLE_EQ(frame->origin().z, 3.0);
}

TEST(Frame, AnObliqueNormalGivesAnOrthonormalFrame) {
    const auto frame = Frame::make(kOrigin, Vector3{.x = 1.0, .y = -2.0, .z = 0.5},
                                   Vector3{.x = 0.3, .y = 4.0, .z = -1.0});
    ASSERT_TRUE(frame.has_value());
    expect_orthonormal(*frame);
    const double length = std::sqrt(1.0 + 4.0 + 0.25);
    expect_vector(frame->z(), 1.0 / length, -2.0 / length, 0.5 / length);
}

TEST(Frame, WorldIsTheModelAxes) {
    const Frame world = Frame::world();
    expect_orthonormal(world);
    expect_vector(world.x(), 1.0, 0.0, 0.0);
    expect_vector(world.z(), 0.0, 0.0, 1.0);
}

TEST(Frame, PlaceMapsLocalCoordinatesIntoModelSpace) {
    // z along model +x, x along model +y: local (1, 2, 3) is 1 along +y,
    // 2 along y = z × x = +z, 3 along +x.
    const auto frame = Frame::make(kOrigin, Vector3{.x = 1.0, .y = 0.0, .z = 0.0},
                                   Vector3{.x = 0.0, .y = 1.0, .z = 0.0});
    ASSERT_TRUE(frame.has_value());
    const Point3 placed = frame->place(Point3{.x = 1.0, .y = 2.0, .z = 3.0});
    EXPECT_NEAR(placed.x, 1.0 + 3.0, kTolerance);
    EXPECT_NEAR(placed.y, 2.0 + 1.0, kTolerance);
    EXPECT_NEAR(placed.z, 3.0 + 2.0, kTolerance);
}

TEST(Frame, RefusesWhatIsNotFinite) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const Vector3 up{.x = 0.0, .y = 0.0, .z = 1.0};
    const Vector3 east{.x = 1.0, .y = 0.0, .z = 0.0};
    EXPECT_EQ(Frame::make(Point3{.x = nan, .y = 0.0, .z = 0.0}, up, east).error(),
              FrameError::NotFinite);
    EXPECT_EQ(Frame::make(kOrigin, Vector3{.x = 0.0, .y = inf, .z = 1.0}, east).error(),
              FrameError::NotFinite);
    EXPECT_EQ(Frame::make(kOrigin, up, Vector3{.x = nan, .y = 0.0, .z = 0.0}).error(),
              FrameError::NotFinite);
    // Finite parts whose length a double cannot hold are still a direction.
    const double huge = std::numeric_limits<double>::max();
    const auto long_normal = Frame::make(kOrigin, Vector3{.x = huge, .y = huge, .z = 0.0},
                                         Vector3{.x = 0.0, .y = 0.0, .z = huge});
    ASSERT_TRUE(long_normal.has_value());
    expect_orthonormal(*long_normal);
    expect_vector(long_normal->z(), std::sqrt(0.5), std::sqrt(0.5), 0.0);
}

TEST(Frame, RefusesANormalOfNoLength) {
    EXPECT_EQ(Frame::make(kOrigin, Vector3{.x = 0.0, .y = 0.0, .z = 0.0},
                          Vector3{.x = 1.0, .y = 0.0, .z = 0.0})
                  .error(),
              FrameError::NoNormal);
}

TEST(Frame, RefusesAHintAlongTheNormal) {
    const Vector3 normal{.x = 0.0, .y = 3.0, .z = 4.0};
    EXPECT_EQ(Frame::make(kOrigin, normal, Vector3{.x = 0.0, .y = 6.0, .z = 8.0}).error(),
              FrameError::HintAlongNormal);
    EXPECT_EQ(Frame::make(kOrigin, normal, Vector3{.x = 0.0, .y = -0.3, .z = -0.4}).error(),
              FrameError::HintAlongNormal);
    EXPECT_EQ(Frame::make(kOrigin, normal, Vector3{.x = 0.0, .y = 0.0, .z = 0.0}).error(),
              FrameError::HintAlongNormal);
    // A hint barely off the normal's line is still a direction across it.
    EXPECT_TRUE(Frame::make(kOrigin, normal, Vector3{.x = 1e-6, .y = 3.0, .z = 4.0}).has_value());
}

TEST(Frame, AHintNearTheNormalStillGivesSquareAxes) {
    // The hint is the normal nudged across it by 1e-8 or 1e-7 of its length:
    // one pass of Gram–Schmidt leaves x off square to z by 3e-8 or 3e-9.
    const Vector3 normal{.x = 0.3, .y = 0.7, .z = 1.1};
    for (const double nudge : {1e-8, 1e-7}) {
        SCOPED_TRACE(nudge);
        const auto frame = Frame::make(
            kOrigin, normal, Vector3{.x = 0.3 + (0.7 * nudge), .y = 0.7 - (0.3 * nudge), .z = 1.1});
        ASSERT_TRUE(frame.has_value());
        expect_orthonormal(*frame);
    }
}

TEST(Frame, SubnormalVectorsGiveFiniteUnitAxes) {
    // The reciprocal of a subnormal length overflows to infinity.
    const auto from_normal = Frame::make(kOrigin, Vector3{.x = 1e-320, .y = 0.0, .z = 0.0},
                                         Vector3{.x = 0.0, .y = 1.0, .z = 0.0});
    ASSERT_TRUE(from_normal.has_value());
    expect_orthonormal(*from_normal);
    expect_vector(from_normal->z(), 1.0, 0.0, 0.0);
    const auto from_hint = Frame::make(kOrigin, Vector3{.x = 0.0, .y = 0.0, .z = 1.0},
                                       Vector3{.x = 1e-310, .y = 0.0, .z = 0.0});
    ASSERT_TRUE(from_hint.has_value());
    expect_orthonormal(*from_hint);
    expect_vector(from_hint->x(), 1.0, 0.0, 0.0);
    // Oblique: the components' few significant bits round their length.
    const auto oblique = Frame::make(kOrigin, Vector3{.x = 1e-320, .y = 1e-320, .z = 0.0},
                                     Vector3{.x = 0.0, .y = 0.0, .z = 1e-315});
    ASSERT_TRUE(oblique.has_value());
    expect_orthonormal(*oblique);
}

// On a surface: z is the normal, the origin sinks `depth` along it, and x
// is the hint across the normal; with no turn, as `make` gives them.
TEST(FrameOnSurface, TableAlongTheNormalAndTheGirdleDepthBelow) {
    const Point3 point{.x = 1.0, .y = 2.0, .z = 3.0};
    const Vector3 normal{.x = 0.0, .y = 3.0, .z = 4.0};
    const Vector3 hint{.x = 1.0, .y = 0.0, .z = 0.0};
    const auto frame = Frame::on_surface(point, normal, Millimetres{0.5}, hint, Degrees{0.0});
    ASSERT_TRUE(frame.has_value());
    expect_orthonormal(*frame);
    expect_vector(frame->z(), 0.0, 0.6, 0.8);
    expect_vector(frame->x(), 1.0, 0.0, 0.0);
    EXPECT_NEAR(frame->origin().x, 1.0, kTolerance);
    EXPECT_NEAR(frame->origin().y, 2.0 - 0.3, kTolerance);
    EXPECT_NEAR(frame->origin().z, 3.0 - 0.4, kTolerance);

    // A depth of 0 leaves the girdle on the surface; a negative one lifts it.
    const auto level = Frame::on_surface(point, normal, Millimetres{0.0}, hint, Degrees{0.0});
    ASSERT_TRUE(level.has_value());
    EXPECT_NEAR(level->origin().y, 2.0, kTolerance);
    const auto raised = Frame::on_surface(point, normal, Millimetres{-1.0}, hint, Degrees{0.0});
    ASSERT_TRUE(raised.has_value());
    EXPECT_NEAR(raised->origin().z, 3.8, kTolerance);
}

// The angle turns x about z, counter-clockwise seen from above the table.
TEST(FrameOnSurface, TheAngleTurnsTheGirdleAboutTheNormal) {
    const Vector3 up{.x = 0.0, .y = 0.0, .z = 1.0};
    const Vector3 hint{.x = 1.0, .y = 0.0, .z = 0.0};
    const auto quarter = Frame::on_surface(kOrigin, up, Millimetres{0.0}, hint, Degrees{90.0});
    ASSERT_TRUE(quarter.has_value());
    expect_orthonormal(*quarter);
    expect_vector(quarter->x(), 0.0, 1.0, 0.0);
    expect_vector(quarter->y(), -1.0, 0.0, 0.0);
    expect_vector(quarter->z(), 0.0, 0.0, 1.0);

    const auto eighth = Frame::on_surface(kOrigin, up, Millimetres{0.0}, hint, Degrees{45.0});
    ASSERT_TRUE(eighth.has_value());
    expect_vector(eighth->x(), std::sqrt(0.5), std::sqrt(0.5), 0.0);

    // On a slanted surface the turn is still about its normal.
    const Vector3 slant{.x = 1.0, .y = 0.0, .z = 1.0};
    const auto turned = Frame::on_surface(kOrigin, slant, Millimetres{0.0},
                                          Vector3{.x = 0.0, .y = 1.0, .z = 0.0}, Degrees{30.0});
    ASSERT_TRUE(turned.has_value());
    expect_orthonormal(*turned);
    EXPECT_NEAR(dot(turned->x(), turned->z()), 0.0, kTolerance);
    EXPECT_NEAR(dot(turned->x(), Vector3{.x = 0.0, .y = 1.0, .z = 0.0}),
                std::cos(std::numbers::pi / 6.0), kTolerance);
}

TEST(FrameOnSurface, RefusesWhatMakeRefusesAndAnInfiniteDepthOrAngle) {
    const Vector3 up{.x = 0.0, .y = 0.0, .z = 1.0};
    const Vector3 hint{.x = 1.0, .y = 0.0, .z = 0.0};
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(Frame::on_surface(kOrigin, up, Millimetres{inf}, hint, Degrees{0.0}).error(),
              FrameError::NotFinite);
    EXPECT_EQ(Frame::on_surface(kOrigin, up, Millimetres{0.0}, hint, Degrees{nan}).error(),
              FrameError::NotFinite);
    EXPECT_EQ(Frame::on_surface(kOrigin, Vector3{.x = 0.0, .y = 0.0, .z = 0.0}, Millimetres{0.0},
                                hint, Degrees{0.0})
                  .error(),
              FrameError::NoNormal);
    EXPECT_EQ(Frame::on_surface(kOrigin, up, Millimetres{0.0}, up, Degrees{0.0}).error(),
              FrameError::HintAlongNormal);
    // A depth that carries the origin past the largest double.
    const Point3 far{.x = 0.0, .y = 0.0, .z = -1e308};
    EXPECT_EQ(Frame::on_surface(far, up, Millimetres{1e308}, hint, Degrees{0.0}).error(),
              FrameError::NotFinite);
}

}  // namespace
}  // namespace lilivy::core
