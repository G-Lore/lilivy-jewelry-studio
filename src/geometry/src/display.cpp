// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/display.hpp"

#include <BRepAdaptor_Curve.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GCPnts_TangentialDeflection.hxx>
#include <GeomAbs_CurveType.hxx>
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
#include <TopoDS_Vertex.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"
#include "topology.hpp"
#include "triangulate.hpp"

namespace lilivy::geometry {

namespace {

using ShapeList = NCollection_List<TopoDS_Shape>;
using EdgeMap = NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher>;
using Ancestors = NCollection_IndexedDataMap<TopoDS_Shape, ShapeList, TopTools_ShapeMapHasher>;
using EdgeFaces = Ancestors;

/// How far, in radians, a sampled free edge may turn between two points:
/// BRepMesh's own default, so wires and face borders look alike.
constexpr double kAngularDeflection = 0.5;

core::Point3 to_point(const gp_Pnt& point) noexcept {
    return core::Point3{.x = point.X(), .y = point.Y(), .z = point.Z()};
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
        if (BRep_Tool::Degenerated(edge) || detail::is_seam(edge, faces)) {
            result.edges.emplace_back();  // Kept, so the indices stay the map's.
            continue;
        }
        std::optional<core::Polyline> line = on_triangles(edge, faces);
        result.edges.push_back(line ? *std::move(line) : sampled(edge, deflection));
    }
    return result;
}

/// The middle of `curve` by its length, if the kernel can measure it.
std::optional<core::Point3> middle(const BRepAdaptor_Curve& curve) {
    const double length = GCPnts_AbscissaPoint::Length(curve);
    constexpr double kHalf = 0.5;
    const GCPnts_AbscissaPoint half{curve, length * kHalf, curve.FirstParameter()};
    if (!half.IsDone()) {
        return std::nullopt;
    }
    return to_point(curve.Value(half.Parameter()));
}

/// The parameters of a circle's quadrant points: where it is furthest along
/// world X projected into its plane (world Y, for a circle square to X),
/// and a quarter turn on from each other.
std::array<double, 4> quadrants(const gp_Circ& circle) {
    const gp_Ax2& frame = circle.Position();
    const gp_Dir& normal = frame.Direction();
    // Below this, world X lies too near the circle's normal to give a
    // direction in its plane.
    constexpr double kTooSteep = 0.1;
    gp_Vec reference{1.0, 0.0, 0.0};
    reference -= gp_Vec{normal} * reference.Dot(gp_Vec{normal});
    if (reference.Magnitude() < kTooSteep) {
        reference = gp_Vec{0.0, 1.0, 0.0};
        reference -= gp_Vec{normal} * reference.Dot(gp_Vec{normal});
    }
    const double start = std::atan2(reference.Dot(gp_Vec{frame.YDirection()}),
                                    reference.Dot(gp_Vec{frame.XDirection()}));
    constexpr double kQuarter = std::numbers::pi / 2.0;
    std::array<double, 4> result{};
    double at = start;
    for (double& quadrant : result) {
        quadrant = at;
        at += kQuarter;
    }
    return result;
}

/// A parameter within this of an edge's end is on the edge.
constexpr double kOnEdge = 1e-9;

/// The parameter congruent to `angle`, modulo a full turn, at or after
/// `first`; an angle a rounding short of `first` is `first`, not a full
/// turn on.
double from_first(double angle, double first) noexcept {
    constexpr double kTurn = 2.0 * std::numbers::pi;
    double after = std::fmod(angle - first, kTurn);
    if (after < 0.0) {
        after += kTurn;
    }
    if (after > kTurn - kOnEdge) {
        after = 0.0;
    }
    return first + after;
}

/// The snaps of `edge`: its middle, and a circle's centre and the
/// quadrants on the edge.
std::vector<core::SnapCandidate> edge_snaps(const TopoDS_Edge& edge) {
    using core::SnapKind;
    std::vector<core::SnapCandidate> snaps;
    // The adaptor applies the edge's placement, to its values and to the
    // circle it gives.
    const BRepAdaptor_Curve curve{edge};
    if (const auto mid = middle(curve)) {
        snaps.push_back({.point = *mid, .kind = SnapKind::Mid});
    }
    if (curve.GetType() != GeomAbs_Circle) {
        return snaps;
    }
    const gp_Circ circle = curve.Circle();
    snaps.push_back({.point = to_point(circle.Location()), .kind = SnapKind::Centre});
    const double first = curve.FirstParameter();
    const double last = curve.LastParameter();
    for (const double quadrant : quadrants(circle)) {
        const double at = from_first(quadrant, first);
        if (at <= last + kOnEdge) {
            snaps.push_back({.point = to_point(curve.Value(at)), .kind = SnapKind::Quad});
        }
    }
    return snaps;
}

/// The points of `shape` a click can snap to, as `display` documents them.
std::vector<core::SnapCandidate> snap_candidates(const TopoDS_Shape& shape) {
    std::vector<core::SnapCandidate> snaps;
    using core::SnapKind;

    NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> vertices;
    TopExp::MapShapes(shape, TopAbs_VERTEX, vertices);
    Ancestors vertex_edges;
    TopExp::MapShapesAndAncestors(shape, TopAbs_VERTEX, TopAbs_EDGE, vertex_edges);
    for (int index = 1; index <= vertices.Extent(); ++index) {
        const TopoDS_Vertex& vertex = TopoDS::Vertex(vertices.FindKey(index));
        snaps.push_back({.point = to_point(BRep_Tool::Pnt(vertex)),
                         .kind = vertex_edges.Contains(vertex) ? SnapKind::End : SnapKind::Point});
    }

    EdgeMap edges;
    TopExp::MapShapes(shape, TopAbs_EDGE, edges);
    EdgeFaces edge_faces;
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, edge_faces);
    const ShapeList no_faces;
    for (int index = 1; index <= edges.Extent(); ++index) {
        const TopoDS_Edge& edge = TopoDS::Edge(edges.FindKey(index));
        const int found = edge_faces.FindIndex(edge);
        const ShapeList& faces = found > 0 ? edge_faces.FindFromIndex(found) : no_faces;
        if (!BRep_Tool::Degenerated(edge) && !detail::is_seam(edge, faces)) {
            const std::vector<core::SnapCandidate> more = edge_snaps(edge);
            snaps.insert(snaps.end(), more.begin(), more.end());
        }
    }
    return snaps;
}

}  // namespace

std::expected<Display, GeometryError> display(const Shape& shape, core::Millimetres deflection,
                                              const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<Display, GeometryError> {
        const TopoDS_Shape& occt = detail::ShapeAccess::occt(shape);
        auto mesh =
            detail::triangulate(occt, deflection, detail::kKernelAngularDeflection, interrupt);
        if (!mesh) {
            return std::unexpected{std::move(mesh).error()};
        }
        return Display{.mesh = *std::move(mesh),
                       .edges = wireframe(occt, deflection),
                       .snaps = snap_candidates(occt)};
    });
}

}  // namespace lilivy::geometry
