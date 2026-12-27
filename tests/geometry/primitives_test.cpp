// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/primitives.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <expected>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <utility>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/display.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;
using core::Vector3;

constexpr double kPi = std::numbers::pi;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();
// Volumes agree with their formulas to this, relative to the volume.
constexpr double kRelative = 1e-6;
constexpr Point3 kOrigin{0.0, 0.0, 0.0};
constexpr Vector3 kUp{0.0, 0.0, 1.0};
// Just shorter than the modeling tolerance: no length, to the project.
const Millimetres kTooShort{std::nextafter(kModelingTolerance.value(), 0.0)};

void expect_rejected(const std::expected<Shape, GeometryError>& result) {
    ASSERT_FALSE(result.has_value()) << "a shape was made";
    EXPECT_EQ(result.error().kind, GeometryErrorKind::InvalidArgument)
        << result.error().message.text();
}

void expect_volume(const std::expected<Shape, GeometryError>& shape, double expected) {
    ASSERT_TRUE(shape.has_value()) << shape.error().message.text();
    const auto cubic_millimetres = volume(*shape);
    ASSERT_TRUE(cubic_millimetres.has_value()) << cubic_millimetres.error().message.text();
    EXPECT_NEAR(*cubic_millimetres, expected, expected * kRelative);
}

/// The box around `shape` as displayed at `deflection`.
core::Aabb bounds_of(const Shape& shape, Millimetres deflection) {
    const auto drawn = display(shape, deflection);
    EXPECT_TRUE(drawn.has_value()) << drawn.error().message.text();
    const auto box = drawn.has_value() ? core::bounds(drawn->mesh) : std::nullopt;
    EXPECT_TRUE(box.has_value());
    return box.value_or(core::Aabb{.min = kOrigin, .max = kOrigin});
}

TEST(MakeSphere, VolumeIsFourThirdsPiRCubed) {
    expect_volume(make_sphere(Point3{1.0, 2.0, 3.0}, Millimetres{4.0}),
                  4.0 / 3.0 * kPi * 4.0 * 4.0 * 4.0);
}

TEST(MakeSphere, RejectsABadCentreOrRadius) {
    expect_rejected(make_sphere(kOrigin, Millimetres{0.0}));
    expect_rejected(make_sphere(kOrigin, Millimetres{-1.0}));
    expect_rejected(make_sphere(kOrigin, kTooShort));
    expect_rejected(make_sphere(kOrigin, Millimetres{kNaN}));
    expect_rejected(make_sphere(kOrigin, Millimetres{kInfinity}));
    expect_rejected(make_sphere(Point3{kNaN, 0.0, 0.0}, Millimetres{1.0}));
    expect_rejected(make_sphere(Point3{0.0, 0.0, kInfinity}, Millimetres{1.0}));
    // The tolerance itself is a length.
    EXPECT_TRUE(make_sphere(kOrigin, kModelingTolerance).has_value());
}

// The extent bounds what meshing a curved face can cost (ADR014): a radius
// or a coordinate beyond it is refused, the extent itself is not.
TEST(MakeSphere, RejectsARadiusOrACentreBeyondTheModelingExtent) {
    const double beyond = std::nextafter(kModelingExtent.value(), kInfinity);
    expect_rejected(make_sphere(kOrigin, Millimetres{beyond}));
    expect_rejected(make_sphere(kOrigin, Millimetres{1e6}));
    expect_rejected(make_sphere(Point3{0.0, -beyond, 0.0}, Millimetres{1.0}));
    EXPECT_TRUE(make_sphere(kOrigin, kModelingExtent).has_value());
    EXPECT_TRUE(
        make_sphere(Point3{0.0, 0.0, kModelingExtent.value()}, Millimetres{1.0}).has_value());
}

TEST(MakeCylinder, VolumeIsPiRSquaredH) {
    expect_volume(make_cylinder(kOrigin, kUp, Millimetres{3.0}, Millimetres{4.0}),
                  kPi * 3.0 * 3.0 * 4.0);
}

// The base is where the cylinder stands and the axis where it rises: one
// along +X from (1, 2, 3) spans x in [1, 5] and is round in y and z.
TEST(MakeCylinder, StandsOnItsBaseAlongItsAxis) {
    const auto cylinder = make_cylinder(Point3{1.0, 2.0, 3.0}, Vector3{2.0, 0.0, 0.0},
                                        Millimetres{1.0}, Millimetres{4.0});
    ASSERT_TRUE(cylinder.has_value()) << cylinder.error().message.text();
    constexpr Millimetres kDeflection{0.01};
    const core::Aabb box = bounds_of(*cylinder, kDeflection);
    EXPECT_NEAR(box.min.x, 1.0, 1e-9);
    EXPECT_NEAR(box.max.x, 5.0, 1e-9);
    EXPECT_NEAR(box.min.y, 1.0, kDeflection.value());
    EXPECT_NEAR(box.max.y, 3.0, kDeflection.value());
    EXPECT_NEAR(box.min.z, 2.0, kDeflection.value());
    EXPECT_NEAR(box.max.z, 4.0, kDeflection.value());
}

TEST(MakeCylinder, RejectsABadBaseAxisRadiusOrHeight) {
    const Millimetres one{1.0};
    expect_rejected(make_cylinder(Point3{kNaN, 0.0, 0.0}, kUp, one, one));
    expect_rejected(make_cylinder(kOrigin, Vector3{0.0, 0.0, 0.0}, one, one));
    expect_rejected(make_cylinder(kOrigin, Vector3{0.0, 0.0, 1e-4}, one, one));
    expect_rejected(make_cylinder(kOrigin, Vector3{kNaN, 0.0, 1.0}, one, one));
    expect_rejected(make_cylinder(kOrigin, Vector3{kInfinity, 0.0, 1.0}, one, one));
    expect_rejected(make_cylinder(kOrigin, kUp, Millimetres{0.0}, one));
    expect_rejected(make_cylinder(kOrigin, kUp, kTooShort, one));
    expect_rejected(make_cylinder(kOrigin, kUp, one, Millimetres{-1.0}));
    expect_rejected(make_cylinder(kOrigin, kUp, one, Millimetres{kInfinity}));
}

TEST(MakeCone, VolumeIsAFrustums) {
    // pi h / 3 (R^2 + R r + r^2); with r = 0, a cone's pi R^2 h / 3.
    expect_volume(make_cone(kOrigin, kUp, Millimetres{3.0}, Millimetres{0.0}, Millimetres{4.0}),
                  kPi * 4.0 / 3.0 * 9.0);
    expect_volume(make_cone(kOrigin, kUp, Millimetres{3.0}, Millimetres{1.0}, Millimetres{4.0}),
                  kPi * 4.0 / 3.0 * (9.0 + 3.0 + 1.0));
    expect_volume(make_cone(kOrigin, kUp, Millimetres{0.0}, Millimetres{2.0}, Millimetres{6.0}),
                  kPi * 6.0 / 3.0 * 4.0);
}

TEST(MakeCone, RejectsEqualRadiiAndBadInputs) {
    const Millimetres one{1.0};
    const Millimetres zero{0.0};
    expect_rejected(make_cone(kOrigin, kUp, one, one, one));
    expect_rejected(make_cone(kOrigin, kUp, zero, zero, one));
    const auto point = make_cone(kOrigin, kUp, zero, zero, one);
    ASSERT_FALSE(point.has_value());
    EXPECT_NE(point.error().message.text().find("radius above 0"), std::string::npos)
        << point.error().message.text();
    expect_rejected(make_cone(kOrigin, kUp, one, Millimetres{1.0 + 1e-4}, one));
    expect_rejected(make_cone(kOrigin, kUp, kTooShort, one, one));
    expect_rejected(make_cone(kOrigin, kUp, Millimetres{-1.0}, one, one));
    expect_rejected(make_cone(kOrigin, kUp, one, Millimetres{kNaN}, one));
    expect_rejected(make_cone(kOrigin, kUp, one, zero, zero));
    expect_rejected(make_cone(kOrigin, Vector3{0.0, 0.0, 0.0}, one, zero, one));
    expect_rejected(make_cone(Point3{0.0, kInfinity, 0.0}, kUp, one, zero, one));
}

TEST(MakeTorus, VolumeIsTwoPiSquaredRRSquared) {
    expect_volume(make_torus(kOrigin, Vector3{1.0, 1.0, 0.0}, Millimetres{9.0}, Millimetres{1.0}),
                  2.0 * kPi * kPi * 9.0 * 1.0 * 1.0);
}

TEST(MakeTorus, RejectsAMinorRadiusNotBelowTheMajor) {
    expect_rejected(make_torus(kOrigin, kUp, Millimetres{2.0}, Millimetres{2.0}));
    expect_rejected(make_torus(kOrigin, kUp, Millimetres{2.0}, Millimetres{3.0}));
    // Smaller, but by less than the tolerance: the tube touches itself.
    expect_rejected(make_torus(kOrigin, kUp, Millimetres{2.0}, Millimetres{2.0 - 1e-4}));
    EXPECT_TRUE(make_torus(kOrigin, kUp, Millimetres{2.0}, Millimetres{1.9}).has_value());
    expect_rejected(make_torus(kOrigin, kUp, Millimetres{2.0}, Millimetres{0.0}));
    expect_rejected(make_torus(kOrigin, kUp, Millimetres{2.0}, kTooShort));
    expect_rejected(make_torus(kOrigin, kUp, Millimetres{kNaN}, Millimetres{1.0}));
    expect_rejected(
        make_torus(kOrigin, Vector3{0.0, 0.0, 0.0}, Millimetres{2.0}, Millimetres{1.0}));
    expect_rejected(make_torus(Point3{kNaN, 0.0, 0.0}, kUp, Millimetres{2.0}, Millimetres{1.0}));
}

// The floor (#5) on a curved face, where it matters: a sphere meshes at the
// floor, and the next double below it is refused before the kernel sees it.
TEST(MakeSphere, DisplaysAtTheDeflectionFloorAndNotBelow) {
    const auto sphere = make_sphere(kOrigin, Millimetres{1.0});
    ASSERT_TRUE(sphere.has_value()) << sphere.error().message.text();
    const auto at_floor = display(*sphere, kDeflectionFloor);
    ASSERT_TRUE(at_floor.has_value()) << at_floor.error().message.text();
    EXPECT_FALSE(at_floor->mesh.triangles.empty());
    for (const Point3& point : at_floor->mesh.positions) {
        EXPECT_NEAR(std::hypot(point.x, point.y, point.z), 1.0, 1e-9);
    }
    const auto below = display(*sphere, Millimetres{std::nextafter(kDeflectionFloor.value(), 0.0)});
    ASSERT_FALSE(below.has_value()) << "a deflection below the floor was taken";
    EXPECT_EQ(below.error().kind, GeometryErrorKind::InvalidArgument);
}

}  // namespace
}  // namespace lilivy::geometry
