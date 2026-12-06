// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/display.hpp"

#include <BRepAdaptor_Curve.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_TangentialDeflection.hxx>
#include <NCollection_IndexedDataMap.hxx>
#include <NCollection_IndexedMap.hxx>
#include <NCollection_List.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <Poly_Triangulation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <optional>
#include <utility>

#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"
#include "triangulate.hpp"

namespace lilivy::geometry {

namespace {

using ShapeList = NCollection_List<TopoDS_Shape>;
using EdgeMap = NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher>;
using EdgeFaces = NCollection_IndexedDataMap<TopoDS_Shape, ShapeList, TopTools_ShapeMapHasher>;

/// How far, in radians, a sampled free edge may turn between two points:
/// BRepMesh's own default, so wires and face borders look alike.
constexpr double kAngularDeflection = 0.5;

core::Point3 to_point(const gp_Pnt& point) noexcept {
    return core::Point3{.x = point.X(), .y = point.Y(), .z = point.Z()};
}

/// Whether `edge` closes one of `faces` onto itself: the seam of a periodic
/// surface, which the kernel stores but nobody drew.
bool is_seam(const TopoDS_Edge& edge, const ShapeList& faces) {
    return std::ranges::any_of(faces, [&edge](const TopoDS_Shape& face) {
        return BRep_Tool::IsClosed(edge, TopoDS::Face(face));
    });
}

/// `edge` as the meshing left it on the first of `faces` that has its
/// polygon, in model space; none if no face has one.
std::optional<core::Polyline> on_triangles(const TopoDS_Edge& edge, const ShapeList& faces) {
    for (const TopoDS_Shape& face : faces) {
        TopLoc_Location location;
        const auto& triangulation = BRep_Tool::Triangulation(TopoDS::Face(face), location);
        if (triangulation.IsNull()) {
            continue;
        }
        const auto& polygon = BRep_Tool::PolygonOnTriangulation(edge, triangulation, location);
        if (polygon.IsNull()) {
            continue;
        }
        // The polygon names nodes of the face's triangulation, which is in
        // the face's own frame, as in tessellate.cpp.
        const gp_Trsf& placement = location.Transformation();
        core::Polyline line;
        line.points.reserve(static_cast<std::size_t>(polygon->NbNodes()));
        for (int node = 1; node <= polygon->NbNodes(); ++node) {
            line.points.push_back(
                to_point(triangulation->Node(polygon->Node(node)).Transformed(placement)));
        }
        return line;
    }
    return std::nullopt;
}

/// `edge` sampled from its curve to within `deflection`, in model space (the
/// adaptor applies the edge's placement).
core::Polyline sampled(const TopoDS_Edge& edge, core::Millimetres deflection) {
    const BRepAdaptor_Curve curve{edge};
    const GCPnts_TangentialDeflection points{curve, kAngularDeflection, deflection.value()};
    core::Polyline line;
    line.points.reserve(static_cast<std::size_t>(points.NbPoints()));
    for (int index = 1; index <= points.NbPoints(); ++index) {
        line.points.push_back(to_point(points.Value(index)));
    }
    return line;
}

/// One polyline for each edge of `shape`, numbered as the kernel's edge map
/// numbers them. `shape` must have been triangulated first.
core::Wireframe wireframe(const TopoDS_Shape& shape, core::Millimetres deflection) {
    EdgeMap edges;
    TopExp::MapShapes(shape, TopAbs_EDGE, edges);
    EdgeFaces edge_faces;
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, edge_faces);
    const ShapeList no_faces;

    core::Wireframe result;
    result.edges.reserve(static_cast<std::size_t>(edges.Extent()));
    for (int index = 1; index <= edges.Extent(); ++index) {
        const TopoDS_Edge& edge = TopoDS::Edge(edges.FindKey(index));
        const int found = edge_faces.FindIndex(edge);
        const ShapeList& faces = found > 0 ? edge_faces.FindFromIndex(found) : no_faces;
        if (BRep_Tool::Degenerated(edge) || is_seam(edge, faces)) {
            result.edges.emplace_back();  // Kept, so the indices stay the map's.
            continue;
        }
        std::optional<core::Polyline> line = on_triangles(edge, faces);
        result.edges.push_back(line ? *std::move(line) : sampled(edge, deflection));
    }
    return result;
}

}  // namespace

std::expected<Display, GeometryError> display(const Shape& shape,
                                              core::Millimetres deflection) noexcept {
    return detail::guarded([&]() -> std::expected<Display, GeometryError> {
        const TopoDS_Shape& occt = detail::ShapeAccess::occt(shape);
        auto mesh = detail::triangulate(occt, deflection);
        if (!mesh) {
            return std::unexpected{std::move(mesh).error()};
        }
        return Display{.mesh = *std::move(mesh), .edges = wireframe(occt, deflection)};
    });
}

}  // namespace lilivy::geometry
