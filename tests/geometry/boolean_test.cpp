// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/boolean.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Tool.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <expected>
#include <numbers>
#include <span>
#include <string>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;
using core::Vector3;

constexpr double kPi = std::numbers::pi;
// Volumes agree with their formulas to this, relative to the volume.
constexpr double kRelative = 1e-6;

/// The box from `low` to `high`, which the layer has no factory for: its
/// boxes start at the origin.
Shape box(const gp_Pnt& low, const gp_Pnt& high) {
    return detail::ShapeAccess::wrap(BRepPrimAPI_MakeBox{low, high}.Shape());
}

/// `shape`, which the test expects to have been made.
Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.value_or(box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{1.0, 1.0, 1.0}));
}

void expect_volume(const Shape& shape, double expected) {
    const auto enclosed = volume(shape);
    ASSERT_TRUE(enclosed.has_value()) << enclosed.error().message.text();
    EXPECT_NEAR(*enclosed, expected, expected * kRelative);
}

void expect_rejected(const std::expected<Shape, GeometryError>& result) {
    ASSERT_FALSE(result.has_value()) << "a shape was made";
    EXPECT_EQ(result.error().kind, GeometryErrorKind::InvalidArgument)
        << result.error().message.text();
}

/// How many of `type` `shape` holds, each counted once per occurrence.
int count(const Shape& shape, TopAbs_ShapeEnum type) {
    int found = 0;
    for (TopExp_Explorer explorer{detail::ShapeAccess::occt(shape), type}; explorer.More();
         explorer.Next()) {
        ++found;
    }
    return found;
}

// Two 10 mm cubes that overlap in a 5 mm cube: 1000 + 1000 - 125.
TEST(Boolean, UnionOfOverlappingBoxes) {
    const std::array solids{box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0}),
                            box(gp_Pnt{5.0, 5.0, 5.0}, gp_Pnt{15.0, 15.0, 15.0})};
    const Shape united = made(boolean_union(solids));
    expect_volume(united, 1875.0);
    EXPECT_EQ(count(united, TopAbs_SOLID), 1);
}

// A cylinder of radius 2 right through a 10 mm cube takes 40π out of it.
TEST(Boolean, BoxMinusACylinderThroughIt) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    const std::array tools{made(make_cylinder(Point3{5.0, 5.0, -1.0}, Vector3{0.0, 0.0, 1.0},
                                              Millimetres{2.0}, Millimetres{12.0}))};
    expect_volume(made(boolean_difference(cube, tools)), 1000.0 - (40.0 * kPi));
}

// Two spheres of radius r whose centres are d apart share a lens of volume
// π (4r + d) (2r - d)² / 12.
TEST(Boolean, IntersectionOfTwoSpheresIsALens) {
    constexpr double kRadius = 5.0;
    constexpr double kApart = 6.0;
    const Shape first = made(make_sphere(Point3{0.0, 0.0, 0.0}, Millimetres{kRadius}));
    const Shape second = made(make_sphere(Point3{kApart, 0.0, 0.0}, Millimetres{kRadius}));
    const double lens =
        kPi * ((4.0 * kRadius) + kApart) * std::pow((2.0 * kRadius) - kApart, 2) / 12.0;
    expect_volume(made(boolean_intersection(first, second)), lens);
}

// Tools that miss the target take nothing from it.
TEST(Boolean, DifferenceWithDisjointToolsLeavesTheTarget) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    const std::array tools{box(gp_Pnt{20.0, 0.0, 0.0}, gp_Pnt{25.0, 5.0, 5.0}),
                           made(make_sphere(Point3{0.0, 0.0, 30.0}, Millimetres{3.0}))};
    const Shape left = made(boolean_difference(cube, tools));
    expect_volume(left, 1000.0);
    EXPECT_EQ(count(left, TopAbs_FACE), 6);
}

// Two boxes side by side, a gap of half the modeling tolerance between
// them, are one box: the gap counts as touching, and the faces that line
// up merge, so the result has a box's six faces.
TEST(Boolean, BoxesSideBySideUniteIntoOneBoxOfSixFaces) {
    const double gap = kModelingTolerance.value() / 2.0;
    const std::array solids{box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0}),
                            box(gp_Pnt{10.0 + gap, 0.0, 0.0}, gp_Pnt{20.0, 10.0, 10.0})};
    const Shape united = made(boolean_union(solids));
    EXPECT_EQ(count(united, TopAbs_SOLID), 1);
    EXPECT_EQ(count(united, TopAbs_FACE), 6);
    const auto enclosed = volume(united);
    ASSERT_TRUE(enclosed.has_value());
    // The gap closed or not: its slab is 10 × 10 × gap, 0.05 mm³.
    EXPECT_NEAR(*enclosed, 2000.0, 0.1);
}

// Solids that do not touch unite into several solids, and that result is
// an input like any other.
TEST(Boolean, ResultOfSeveralSolidsIsAnInput) {
    const std::array apart{box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{2.0, 2.0, 2.0}),
                           box(gp_Pnt{5.0, 0.0, 0.0}, gp_Pnt{7.0, 2.0, 2.0})};
    const Shape pair = made(boolean_union(apart));
    EXPECT_EQ(count(pair, TopAbs_SOLID), 2);
    const Shape slab = box(gp_Pnt{-1.0, -1.0, 1.0}, gp_Pnt{8.0, 3.0, 3.0});
    expect_volume(made(boolean_intersection(pair, slab)), 8.0);
}

/// The tolerance of each vertex and then each edge of `shape`, in the
/// order the kernel explores them.
std::vector<double> tolerances(const Shape& shape) {
    std::vector<double> found;
    const TopoDS_Shape& occt = detail::ShapeAccess::occt(shape);
    for (TopExp_Explorer vertex{occt, TopAbs_VERTEX}; vertex.More(); vertex.Next()) {
        found.push_back(BRep_Tool::Tolerance(TopoDS::Vertex(vertex.Current())));
    }
    for (TopExp_Explorer edge{occt, TopAbs_EDGE}; edge.More(); edge.Next()) {
        found.push_back(BRep_Tool::Tolerance(TopoDS::Edge(edge.Current())));
    }
    return found;
}

// The inputs are as they were: a boolean makes a new shape. Boxes a hair
// apart, each with corners a hair from the other's edges, are the case
// that tests it: the kernel, where it is allowed to, raises the
// tolerances of both inputs' vertices and edges to close the gap, in the
// inputs themselves.
TEST(Boolean, InputsAreUnchanged) {
    const double gap = kModelingTolerance.value() / 2.0;
    const std::array solids{box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0}),
                            box(gp_Pnt{10.0 + gap, 5.0, 0.0}, gp_Pnt{20.0, 15.0, 10.0})};
    const std::vector<double> first = tolerances(solids[0]);
    const std::vector<double> second = tolerances(solids[1]);
    static_cast<void>(made(boolean_union(solids)));
    EXPECT_EQ(tolerances(solids[0]), first);
    EXPECT_EQ(tolerances(solids[1]), second);
    static_cast<void>(made(boolean_difference(solids[0], std::span{solids}.subspan(1))));
    EXPECT_EQ(tolerances(solids[0]), first);
    EXPECT_EQ(tolerances(solids[1]), second);
    expect_volume(solids[0], 1000.0);
}

// A shape that is not solids is named by its place among the inputs.
TEST(Boolean, RejectsACurveNamingItsPlace) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    const Shape circle =
        made(make_circle(Point3{5.0, 5.0, 5.0}, Vector3{0.0, 0.0, 1.0}, Millimetres{2.0}));
    const auto expect_named = [](const std::expected<Shape, GeometryError>& result,
                                 const std::string& name) {
        expect_rejected(result);
        if (!result.has_value()) {
            EXPECT_EQ(result.error().message.text(), name + " must be a solid");
        }
    };
    expect_named(boolean_union(std::array{cube, circle}), "input 2");
    expect_named(boolean_union(std::array{cube, cube, circle}), "input 3");
    expect_named(boolean_difference(cube, std::array{cube, circle}), "input 3");
    expect_named(boolean_difference(circle, std::array{cube}), "input 1");
    expect_named(boolean_intersection(cube, circle), "input 2");
}

TEST(Boolean, RejectsTooFewInputs) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    expect_rejected(boolean_union(std::array{cube}));
    expect_rejected(boolean_union(std::span<const Shape>{}));
    expect_rejected(boolean_difference(cube, std::span<const Shape>{}));
}

// No shared volume, whether the solids are apart or only touch, is no
// intersection.
TEST(Boolean, RejectsAnIntersectionOfSolidsThatDoNotOverlap) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    expect_rejected(
        boolean_intersection(cube, box(gp_Pnt{20.0, 0.0, 0.0}, gp_Pnt{30.0, 10.0, 10.0})));
    expect_rejected(
        boolean_intersection(cube, box(gp_Pnt{10.0, 0.0, 0.0}, gp_Pnt{20.0, 10.0, 10.0})));
}

TEST(Boolean, RejectsADifferenceThatLeavesNothing) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    const std::array tools{box(gp_Pnt{-1.0, -1.0, -1.0}, gp_Pnt{11.0, 11.0, 11.0})};
    expect_rejected(boolean_difference(cube, tools));
}

}  // namespace
}  // namespace lilivy::geometry
