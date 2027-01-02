// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the pieces of the `.3dm` writer's
// converter (rhino_out.cpp), each in a source of its own. clang's
// analyzer, inlining kernel code into its caller, reports a release in
// `Standard_Transient` that never happens wherever a handle it cannot
// follow is dropped, and it does not follow a call into another source.
// rhino_out_nurbs.cpp makes every kernel handle a face needs and copies
// kernel B-splines into openNURBS's, rhino_out_span.cpp cuts periodic ones
// open, rhino_out_face.cpp makes a face and its loops on them, and
// rhino_out.cpp the vertices, edges and curves, and calls them.

#include <Geom2d_BSplineCurve.hxx>
#include <Geom2d_Curve.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <NCollection_IndexedMap.hxx>
#include <Standard_Handle.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Vertex.hxx>

#include <memory>
#include <vector>

#include "lilivy/core/message.hpp"
#include "rhino_include.hpp"

namespace lilivy::geometry::detail {

using ShapeIndex = NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher>;

/// `curve` as an openNURBS curve in space. False if openNURBS refuses it.
[[nodiscard]] bool nurbs_of(const Geom_BSplineCurve& curve, ON_NurbsCurve& nurbs);

/// `curve`, a parameter curve, as an openNURBS curve in the plane. False
/// if openNURBS refuses it.
[[nodiscard]] bool nurbs_of(const Geom2d_BSplineCurve& curve, ON_NurbsCurve& nurbs);

/// `surface` as an openNURBS surface. False if openNURBS refuses it.
[[nodiscard]] bool nurbs_of(const Geom_BSplineSurface& surface, ON_NurbsSurface& nurbs);

/// The part of `curve`, a parameter curve, from `first` to `last`, as an
/// openNURBS curve in the plane, backwards where `reversed`. Null if it
/// cannot be made.
[[nodiscard]] std::unique_ptr<ON_NurbsCurve> trim_curve(
    const opencascade::handle<Geom2d_Curve>& curve, double first, double last, bool reversed);

/// The surface of `face`, a copy of its own, placed, as openNURBS's. Null
/// if it cannot be made.
[[nodiscard]] std::unique_ptr<ON_NurbsSurface> face_surface(const TopoDS_Face& face);

/// `shape` with each face, and each edge, that lies on a periodic spline
/// outside the one span its knots name, or across the end of it, on a copy
/// cut open where the face or edge starts, with no period. Where a face goes
/// all the way round between two edges, all the shape's faces are then sewn, as
/// openNURBS asks for one edge, a seam, where a surface closes. The parameters
/// are as they were, and so is the rest of the shape, a copy: `shape` is not
/// changed. The kernel converts no boundary of a face that runs across a
/// period's end (`BRepBuilderAPI_NurbsConvert` throws). Call it inside
/// `guarded`.
[[nodiscard]] TopoDS_Shape with_open_splines(const TopoDS_Shape& shape);

/// What a shape's B-rep is built from: its vertices and edges, numbered
/// as the kernel maps them, and each edge's index in the B-rep.
struct Parts {
    ON_Brep* brep = nullptr;
    ShapeIndex vertices;
    ShapeIndex edges;
    /// By the edge's place in `edges`, from 1; -1 for a degenerated edge.
    std::vector<int> edge_at;
};

/// The B-rep's vertex for `vertex`.
inline int vertex_index(const Parts& parts, const TopoDS_Vertex& vertex) {
    return parts.vertices.FindIndex(vertex) - 1;
}

/// `oriented`, a face of the shape turned as it is there, as a face of
/// the B-rep, on the vertices and edges `parts` has made: a loop for each
/// of its wires, the outer one first. False, with `failure` set, if it
/// cannot be made.
[[nodiscard]] bool add_face(Parts& parts, const TopoDS_Face& oriented, core::Message& failure);

}  // namespace lilivy::geometry::detail
