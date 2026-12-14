// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/shape.hpp"

#include <BRep_Tool.hxx>
#include <Geom2d_Curve.hxx>
#include <Geom_Curve.hxx>
#include <Geom_Surface.hxx>
#include <Standard_Transient.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <expected>
#include <set>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/fillet.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;

constexpr double kSide = 10.0;
// Volumes agree with their formulas to this, relative to the volume.
constexpr double kRelative = 1e-6;

/// `shape`, which the test expects to have been made.
Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message;
    return shape.value_or(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}).value());
}

Shape cube() { return made(make_box(Millimetres{kSide}, Millimetres{kSide}, Millimetres{kSide})); }

void expect_volume(const Shape& shape, double expected) {
    const auto enclosed = volume(shape);
    ASSERT_TRUE(enclosed.has_value()) << enclosed.error().message;
    EXPECT_NEAR(*enclosed, expected, expected * kRelative);
}

/// What `shape` is made of in the kernel, each part by its address: the
/// faces, edges and vertices (their `TShape`s), and the surfaces, curves
/// and curves on surfaces under them.
struct Parts {
    std::set<const Standard_Transient*> topology;
    std::set<const Standard_Transient*> geometry;
};

Parts parts_of(const Shape& shape) {
    const TopoDS_Shape& occt = detail::ShapeAccess::occt(shape);
    Parts parts;
    for (const TopAbs_ShapeEnum kind : {TopAbs_FACE, TopAbs_EDGE, TopAbs_VERTEX}) {
        for (TopExp_Explorer found{occt, kind}; found.More(); found.Next()) {
            parts.topology.insert(found.Current().TShape().get());
        }
    }
    for (TopExp_Explorer found{occt, TopAbs_FACE}; found.More(); found.Next()) {
        const TopoDS_Face& face = TopoDS::Face(found.Current());
        parts.geometry.insert(BRep_Tool::Surface(face).get());
        for (TopExp_Explorer edges{face, TopAbs_EDGE}; edges.More(); edges.Next()) {
            const TopoDS_Edge& edge = TopoDS::Edge(edges.Current());
            double first = 0.0;
            double last = 0.0;
            if (const auto curve = BRep_Tool::Curve(edge, first, last); !curve.IsNull()) {
                parts.geometry.insert(curve.get());
            }
            if (const auto on_face = BRep_Tool::CurveOnSurface(edge, face, first, last);
                !on_face.IsNull()) {
                parts.geometry.insert(on_face.get());
            }
        }
    }
    return parts;
}

/// How many of `copy`'s parts are also `source`'s.
std::size_t shared(const std::set<const Standard_Transient*>& source,
                   const std::set<const Standard_Transient*>& copy) {
    std::size_t count = 0;
    for (const Standard_Transient* part : copy) {
        count += source.contains(part) ? 1U : 0U;
    }
    return count;
}

void expect_isolated(const Shape& source) {
    const Shape copy = made(isolated(source));
    const Parts from = parts_of(source);
    const Parts to = parts_of(copy);
    ASSERT_FALSE(to.topology.empty());
    ASSERT_FALSE(to.geometry.empty());
    EXPECT_EQ(shared(from.topology, to.topology), 0U) << "a face, edge or vertex is shared";
    EXPECT_EQ(shared(from.geometry, to.geometry), 0U) << "a surface or curve is shared";
    const auto source_volume = volume(source);
    ASSERT_TRUE(source_volume.has_value());
    expect_volume(copy, *source_volume);
}

// An isolated copy shares no part with its source, down to the surfaces
// and curves: a copy of the faces and edges alone (`copyGeom` false)
// would still share them.
TEST(Isolated, FilletedBoxSharesNothing) {
    const std::array edge{EdgeId{0}};
    expect_isolated(made(fillet(cube(), edge, Millimetres{1.0})));
}

TEST(Isolated, TorusSharesNothing) {
    expect_isolated(made(make_torus({.x = 0.0, .y = 0.0, .z = 0.0}, {.x = 0.0, .y = 0.0, .z = 1.0},
                                    Millimetres{5.0}, Millimetres{1.5})));
}

}  // namespace
}  // namespace lilivy::geometry
