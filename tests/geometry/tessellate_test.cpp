// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/tessellate.hpp"

#include <TopLoc_Location.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <limits>
#include <utility>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;

constexpr double kDeflection = 0.1;
constexpr double kUnitTolerance = 1e-6;

// The box most tests mesh: (0, 0, 0) to (10, 20, 5).
constexpr Point3 kBoxMin{0.0, 0.0, 0.0};
constexpr Point3 kBoxMax{10.0, 20.0, 5.0};
constexpr Point3 kBoxCentre{5.0, 10.0, 2.5};

// .value() throws if the box was refused, which GoogleTest reports as a
// failure of the test that asked for it.
Shape make_test_box() {
    auto box = make_box(Millimetres{kBoxMax.x}, Millimetres{kBoxMax.y}, Millimetres{kBoxMax.z});
    return std::move(box).value();
}

core::Mesh mesh_of(const Shape& shape) {
    auto mesh = tessellate(shape, Millimetres{kDeflection});
    EXPECT_TRUE(mesh.has_value()) << mesh.error().message.text();
    return mesh.has_value() ? *std::move(mesh) : core::Mesh{};
}

void expect_near(const Point3& actual, const Point3& expected) {
    EXPECT_NEAR(actual.x, expected.x, kDeflection);
    EXPECT_NEAR(actual.y, expected.y, kDeflection);
    EXPECT_NEAR(actual.z, expected.z, kDeflection);
}

double dot(const Point3& a, const Point3& b) { return (a.x * b.x) + (a.y * b.y) + (a.z * b.z); }

Point3 minus(const Point3& a, const Point3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

Point3 cross(const Point3& a, const Point3& b) {
    return {(a.y * b.z) - (a.z * b.y), (a.z * b.x) - (a.x * b.z), (a.x * b.y) - (a.y * b.x)};
}

Point3 centroid(const Point3& a, const Point3& b, const Point3& c) {
    return {(a.x + b.x + c.x) / 3.0, (a.y + b.y + c.y) / 3.0, (a.z + b.z + c.z) / 3.0};
}

Point3 widen(const core::Vec3f& v) {
    return {static_cast<double>(v.x), static_cast<double>(v.y), static_cast<double>(v.z)};
}

TEST(Tessellate, BoundsMatchTheBox) {
    const core::Mesh mesh = mesh_of(make_test_box());
    ASSERT_FALSE(mesh.triangles.empty());
    for (const auto& triangle : mesh.triangles) {
        for (const auto index : triangle) {
            ASSERT_LT(index, mesh.positions.size());
        }
    }
    const auto box = core::bounds(mesh);
    ASSERT_TRUE(box.has_value());
    expect_near(box->min, kBoxMin);
    expect_near(box->max, kBoxMax);
}

// A located shape keeps its triangles in its own frame; only the location
// puts them in the model. Moving the box tells applying it from ignoring it,
// which a box at the origin cannot.
TEST(Tessellate, AppliesTheShapeLocation) {
    const Shape box = make_test_box();
    gp_Trsf shift;
    shift.SetTranslation(gp_Vec{5.0, 5.0, 5.0});
    const TopLoc_Location location{shift};
    const TopoDS_Shape moved_occt = detail::ShapeAccess::occt(box).Moved(location);
    const Shape moved = detail::ShapeAccess::wrap(moved_occt);

    const auto bounds = core::bounds(mesh_of(moved));
    ASSERT_TRUE(bounds.has_value());
    expect_near(bounds->min, Point3{5.0, 5.0, 5.0});
    expect_near(bounds->max, Point3{15.0, 25.0, 10.0});
}

// Every triangle's right-hand normal points away from the centre of the
// box. A box has faces of both orientations, so ignoring a face's
// orientation turns some of its triangles inward.
TEST(Tessellate, TrianglesWindOutward) {
    const core::Mesh mesh = mesh_of(make_test_box());
    ASSERT_FALSE(mesh.triangles.empty());
    for (const auto& [first, second, third] : mesh.triangles) {
        const Point3& a = mesh.positions.at(first);
        const Point3& b = mesh.positions.at(second);
        const Point3& c = mesh.positions.at(third);
        const Point3 normal = cross(minus(b, a), minus(c, a));
        EXPECT_GT(dot(normal, minus(centroid(a, b, c), kBoxCentre)), 0.0) << "winds inward";
    }
}

TEST(Tessellate, NormalsAreUnitAndOutward) {
    const core::Mesh mesh = mesh_of(make_test_box());
    ASSERT_EQ(mesh.normals.size(), mesh.positions.size());
    for (std::size_t index = 0; index < mesh.normals.size(); ++index) {
        const Point3 normal = widen(mesh.normals.at(index));
        EXPECT_NEAR(std::sqrt(dot(normal, normal)), 1.0, kUnitTolerance);
        EXPECT_GT(dot(normal, minus(mesh.positions.at(index), kBoxCentre)), 0.0);
    }
}

TEST(Tessellate, RejectsADeflectionThatIsNotPositive) {
    const Shape box = make_test_box();
    for (const double deflection : {0.0, -0.1, std::numeric_limits<double>::quiet_NaN()}) {
        const auto mesh = tessellate(box, Millimetres{deflection});
        ASSERT_FALSE(mesh.has_value()) << "deflection " << deflection;
        EXPECT_EQ(mesh.error().kind, GeometryErrorKind::InvalidArgument);
    }
}

// The floor itself is accepted and the next double below it is not (#5).
// A box is enough: the check comes before the kernel, whatever the faces.
TEST(Tessellate, RejectsADeflectionBelowTheFloor) {
    const Shape box = make_test_box();
    const auto at_floor = tessellate(box, kDeflectionFloor);
    EXPECT_TRUE(at_floor.has_value()) << at_floor.error().message.text();
    const double below = std::nextafter(kDeflectionFloor.value(), 0.0);
    const auto mesh = tessellate(box, Millimetres{below});
    ASSERT_FALSE(mesh.has_value()) << "a deflection below the floor was taken";
    EXPECT_EQ(mesh.error().kind, GeometryErrorKind::InvalidArgument);
}

}  // namespace
}  // namespace lilivy::geometry
