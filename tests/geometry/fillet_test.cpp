// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/fillet.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Tool.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shape.hxx>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <numbers>
#include <span>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/display.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;
using core::Vector3;

constexpr double kPi = std::numbers::pi;
// Volumes agree with their formulas to this, relative to the volume.
constexpr double kRelative = 1e-6;
constexpr Millimetres kDeflection{0.05};

Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.value_or(detail::ShapeAccess::wrap(BRepPrimAPI_MakeBox{1.0, 1.0, 1.0}.Shape()));
}

Shape cube() { return made(make_box(Millimetres{10.0}, Millimetres{10.0}, Millimetres{10.0})); }

void expect_volume(const Shape& shape, double expected) {
    const auto enclosed = volume(shape);
    ASSERT_TRUE(enclosed.has_value()) << enclosed.error().message.text();
    EXPECT_NEAR(*enclosed, expected, expected * kRelative);
}

void expect_failure(const std::expected<Shape, GeometryError>& result, GeometryErrorKind kind) {
    ASSERT_FALSE(result.has_value()) << "a shape was made";
    EXPECT_EQ(result.error().kind, kind) << result.error().message.text();
}

/// The ids of every edge `display` draws for `shape`.
std::vector<EdgeId> drawn_edges(const Shape& shape) {
    const auto shown = display(shape, kDeflection);
    EXPECT_TRUE(shown.has_value()) << shown.error().message.text();
    std::vector<EdgeId> ids;
    if (shown) {
        for (std::size_t index = 0; index < shown->edges.edges.size(); ++index) {
            if (shown->edges.edges[index].points.size() >= 2) {
                ids.emplace_back(static_cast<std::uint32_t>(index));
            }
        }
    }
    return ids;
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

// Rounding one 10 mm edge to r = 1 takes out the corner of a 1 mm square
// less a quarter circle, along the edge: (1 - π/4) · 10.
TEST(Fillet, OneEdgeOfACube) {
    const std::array edge{EdgeId{0}};
    expect_volume(made(fillet(cube(), edge, Millimetres{1.0})),
                  1000.0 - ((1.0 - (kPi / 4.0)) * 10.0));
}

// Bevelling one 10 mm edge by 1 mm takes out a right triangle of legs 1
// along it: 0.5 · 10.
TEST(Chamfer, OneEdgeOfACube) {
    const std::array edge{EdgeId{0}};
    expect_volume(made(chamfer(cube(), edge, Millimetres{1.0})), 1000.0 - 5.0);
}

// All twelve edges rounded make a rounded cube: the core, six slabs, twelve
// quarter cylinders and eight eighths of a sphere.
TEST(Fillet, EveryEdgeOfACube) {
    const Shape solid = cube();
    const std::vector<EdgeId> edges = drawn_edges(solid);
    ASSERT_EQ(edges.size(), 12U);
    constexpr double kRadius = 1.0;
    constexpr double kInner = 10.0 - (2.0 * kRadius);
    const double rounded = std::pow(kInner, 3) + (6.0 * kRadius * kInner * kInner) +
                           (3.0 * kPi * kRadius * kRadius * kInner) +
                           (4.0 / 3.0 * kPi * std::pow(kRadius, 3));
    expect_volume(made(fillet(solid, edges, Millimetres{kRadius})), rounded);
}

// An edge named twice is rounded once.
TEST(Fillet, RepeatedEdgeCountsOnce) {
    const std::array edges{EdgeId{3}, EdgeId{3}};
    expect_volume(made(fillet(cube(), edges, Millimetres{1.0})),
                  1000.0 - ((1.0 - (kPi / 4.0)) * 10.0));
}

// A radius wider than the faces beside the edge does not fit on them. The
// kernel's refusal is a failure, not an exception, and names the edge.
TEST(Fillet, RadiusTooLargeIsAKernelFailure) {
    const std::array edge{EdgeId{0}};
    const auto result = fillet(cube(), edge, Millimetres{11.0});
    expect_failure(result, GeometryErrorKind::KernelFailure);
    if (!result) {
        EXPECT_EQ(result.error().message.text(), "the fillet failed at edge 0");
    }
}

TEST(Fillet, RejectsAnIdPastTheEdges) {
    const std::array edges{EdgeId{12}};
    expect_failure(fillet(cube(), edges, Millimetres{1.0}), GeometryErrorKind::InvalidArgument);
    expect_failure(chamfer(cube(), edges, Millimetres{1.0}), GeometryErrorKind::InvalidArgument);
    const std::array far{EdgeId{0xFFFF'FFFFU}};
    expect_failure(fillet(cube(), far, Millimetres{1.0}), GeometryErrorKind::InvalidArgument);
}

// A cylinder's seam, which `display` leaves empty, is no edge to round.
TEST(Fillet, RejectsASeam) {
    const Shape cylinder = made(make_cylinder(Point3{0.0, 0.0, 0.0}, Vector3{0.0, 0.0, 1.0},
                                              Millimetres{2.0}, Millimetres{5.0}));
    const auto shown = display(cylinder, kDeflection);
    ASSERT_TRUE(shown.has_value()) << shown.error().message.text();
    std::vector<EdgeId> empty;
    for (std::size_t index = 0; index < shown->edges.edges.size(); ++index) {
        if (shown->edges.edges[index].points.empty()) {
            empty.emplace_back(static_cast<std::uint32_t>(index));
        }
    }
    ASSERT_EQ(empty.size(), 1U);
    expect_failure(fillet(cylinder, empty, Millimetres{0.5}), GeometryErrorKind::InvalidArgument);
}

TEST(Fillet, RejectsNoEdgesABadSizeAndACurve) {
    const std::array edge{EdgeId{0}};
    EXPECT_TRUE(is_solids(cube()));
    expect_failure(fillet(cube(), std::span<const EdgeId>{}, Millimetres{1.0}),
                   GeometryErrorKind::InvalidArgument);
    expect_failure(fillet(cube(), edge, Millimetres{0.0}), GeometryErrorKind::InvalidArgument);
    expect_failure(chamfer(cube(), edge, Millimetres{-1.0}), GeometryErrorKind::InvalidArgument);
    const Shape circle =
        made(make_circle(Point3{0.0, 0.0, 0.0}, Vector3{0.0, 0.0, 1.0}, Millimetres{2.0}));
    expect_failure(fillet(circle, edge, Millimetres{0.5}), GeometryErrorKind::InvalidArgument);
    EXPECT_FALSE(is_solids(circle));
}

// The solid is as it was: a fillet makes a new shape.
TEST(Fillet, InputIsUnchanged) {
    const Shape solid = cube();
    const std::vector<double> before = tolerances(solid);
    static_cast<void>(made(fillet(solid, drawn_edges(solid), Millimetres{1.0})));
    static_cast<void>(made(chamfer(solid, drawn_edges(solid), Millimetres{1.0})));
    EXPECT_EQ(tolerances(solid), before);
    expect_volume(solid, 1000.0);
}

// The edges of a hole a boolean made, picked by their place in `display`'s
// wireframe, round as the edges of a primitive do: the two rims of a 2 mm
// hole through a 10 mm cube, to r = 0.5. Each takes out the corner of a
// square less a quarter circle, swept round the axis at the corner's
// centroid (Pappus), which lies (10 - 3π) / (12 - 3π) · r out from the rim.
TEST(Fillet, RimsOfAHoleInABooleanResult) {
    constexpr double kHole = 2.0;
    constexpr double kRadius = 0.5;
    const std::array tools{made(make_cylinder(Point3{5.0, 5.0, -1.0}, Vector3{0.0, 0.0, 1.0},
                                              Millimetres{kHole}, Millimetres{12.0}))};
    const Shape holed = made(boolean_difference(cube(), tools));
    const auto shown = display(holed, kDeflection);
    ASSERT_TRUE(shown.has_value()) << shown.error().message.text();
    std::vector<EdgeId> rims;
    for (std::size_t index = 0; index < shown->edges.edges.size(); ++index) {
        const core::Polyline& line = shown->edges.edges[index];
        const bool on_rim =
            line.points.size() >= 2 && std::ranges::all_of(line.points, [](const Point3& point) {
                const double from_axis = std::hypot(point.x - 5.0, point.y - 5.0);
                const bool at_face = std::abs(point.z) < 1e-6 || std::abs(point.z - 10.0) < 1e-6;
                return std::abs(from_axis - kHole) < 1e-3 && at_face;
            });
        if (on_rim) {
            rims.emplace_back(static_cast<std::uint32_t>(index));
        }
    }
    ASSERT_EQ(rims.size(), 2U);
    const double corner = (1.0 - (kPi / 4.0)) * kRadius * kRadius;
    const double centroid = kHole + ((10.0 - (3.0 * kPi)) / (12.0 - (3.0 * kPi)) * kRadius);
    const double rounded = 1000.0 - (40.0 * kPi) - (2.0 * 2.0 * kPi * centroid * corner);
    expect_volume(made(fillet(holed, rims, Millimetres{kRadius})), rounded);
}

}  // namespace
}  // namespace lilivy::geometry
