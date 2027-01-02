// SPDX-License-Identifier: GPL-3.0-or-later
#include "rhino_out.hpp"

#include <BRepBuilderAPI_NurbsConvert.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <BRep_Tool.hxx>
#include <GeomConvert.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_Curve.hxx>
#include <Geom_TrimmedCurve.hxx>
#include <NCollection_Map.hxx>
#include <Standard_Handle.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Pnt.hxx>

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include "lilivy/core/message.hpp"
#include "make_handle.hpp"
#include "rhino_include.hpp"
#include "rhino_out_parts.hpp"

namespace lilivy::geometry::detail {

namespace {

/// The part of `curve` from `first` to `last`, placed by `location`, as an
/// openNURBS curve running from `start` to `end` exactly, or backwards
/// where `reversed`. Null if it cannot be made.
std::unique_ptr<ON_NurbsCurve> edge_curve(const opencascade::handle<Geom_Curve>& curve,
                                          double first, double last,
                                          const TopLoc_Location& location, const gp_Pnt& start,
                                          const gp_Pnt& end, bool reversed) {
    // A copy of the curve's own: the shape's is never changed.
    const opencascade::handle<Geom_BSplineCurve> part = GeomConvert::CurveToBSplineCurve(
        make_handle_as<Geom_Curve, Geom_TrimmedCurve>(curve, first, last));
    if (part.IsNull()) {
        return {};
    }
    if (part->IsPeriodic()) {
        part->SetNotPeriodic();
    }
    if (!location.IsIdentity()) {
        part->Transform(location.Transformation());
    }
    auto nurbs = std::make_unique<ON_NurbsCurve>();
    if (!nurbs_of(*part, *nurbs) ||
        !nurbs->SetStartPoint(ON_3dPoint{start.X(), start.Y(), start.Z()}) ||
        !nurbs->SetEndPoint(ON_3dPoint{end.X(), end.Y(), end.Z()}) ||
        (reversed && !nurbs->Reverse())) {
        return {};
    }
    return nurbs;
}

/// A B-rep edge for each edge of `parts` that is not degenerated. False,
/// with `failure` set, if one cannot be made.
bool add_edges(Parts& parts, core::Message& failure) {
    ON_Brep& brep = *parts.brep;
    parts.edge_at.assign(static_cast<std::size_t>(parts.edges.Extent()) + 1, -1);
    for (int index = 1; index <= parts.edges.Extent(); ++index) {
        const TopoDS_Edge forward = TopoDS::Edge(parts.edges(index).Oriented(TopAbs_FORWARD));
        if (BRep_Tool::Degenerated(forward)) {
            continue;
        }
        TopoDS_Vertex first;
        TopoDS_Vertex last;
        TopExp::Vertices(forward, first, last);
        TopLoc_Location location;
        double from = 0.0;
        double to = 0.0;
        const opencascade::handle<Geom_Curve>& curve =
            BRep_Tool::Curve(forward, location, from, to);
        if (first.IsNull() || last.IsNull() || curve.IsNull()) {
            failure =
                core::phrase("Message", "has an edge with no curve in space between two vertices");
            return false;
        }
        std::unique_ptr<ON_NurbsCurve> made = edge_curve(
            curve, from, to, location, BRep_Tool::Pnt(first), BRep_Tool::Pnt(last), false);
        if (made == nullptr) {
            failure =
                core::phrase("Message", "has an edge whose curve cannot be made a NURBS curve");
            return false;
        }
        const int start = vertex_index(parts, first);
        const int end = vertex_index(parts, last);
        // The B-rep owns its curves from here.
        const int curve_index = brep.AddEdgeCurve(made.release());
        parts.edge_at[static_cast<std::size_t>(index)] =
            brep.NewEdge(brep.m_V[start], brep.m_V[end], curve_index, nullptr,
                         BRep_Tool::Tolerance(forward))
                .m_edge_index;
    }
    return true;
}

}  // namespace

std::unique_ptr<ON_Brep> brep_of(const TopoDS_Shape& shape, core::Message& failure) {
    // On a copy: the shape given, the caller's, is never changed.
    BRepBuilderAPI_NurbsConvert converted{with_open_splines(shape), true};
    if (!converted.IsDone()) {
        failure = core::phrase("Message", "cannot be made NURBS");
        return {};
    }
    return brep_of_nurbs(converted.Shape(), failure);
}

std::unique_ptr<ON_Brep> brep_of_nurbs(const TopoDS_Shape& nurbs, core::Message& failure) {
    auto brep = std::make_unique<ON_Brep>();
    Parts parts;
    parts.brep = brep.get();
    TopExp::MapShapes(nurbs, TopAbs_VERTEX, parts.vertices);
    TopExp::MapShapes(nurbs, TopAbs_EDGE, parts.edges);
    for (int index = 1; index <= parts.vertices.Extent(); ++index) {
        const TopoDS_Vertex& vertex = TopoDS::Vertex(parts.vertices(index));
        const gp_Pnt point = BRep_Tool::Pnt(vertex);
        brep->NewVertex(ON_3dPoint{point.X(), point.Y(), point.Z()}, BRep_Tool::Tolerance(vertex));
    }
    if (!add_edges(parts, failure)) {
        return {};
    }
    NCollection_Map<TopoDS_Shape, TopTools_ShapeMapHasher> seen;
    for (TopExp_Explorer faces{nurbs, TopAbs_FACE}; faces.More(); faces.Next()) {
        if (seen.Add(faces.Current()) && !add_face(parts, TopoDS::Face(faces.Current()), failure)) {
            return {};
        }
    }
    // The kernel's tolerances, set above, kept; the rest openNURBS's own.
    brep->SetTrimTypeFlags();
    constexpr bool kLazy = true;
    brep->SetTolerancesBoxesAndFlags(kLazy);
    return brep;
}

namespace {

/// `edge`, running as it does where it was met, as an openNURBS curve
/// between its vertices. Null if it cannot be made.
std::unique_ptr<ON_NurbsCurve> loose_curve(const TopoDS_Edge& edge) {
    const TopoDS_Edge forward = TopoDS::Edge(edge.Oriented(TopAbs_FORWARD));
    TopoDS_Vertex first;
    TopoDS_Vertex last;
    TopExp::Vertices(forward, first, last);
    TopLoc_Location location;
    double from = 0.0;
    double to = 0.0;
    const opencascade::handle<Geom_Curve>& curve = BRep_Tool::Curve(forward, location, from, to);
    if (first.IsNull() || last.IsNull() || curve.IsNull()) {
        return {};
    }
    return edge_curve(curve, from, to, location, BRep_Tool::Pnt(first), BRep_Tool::Pnt(last),
                      edge.Orientation() == TopAbs_REVERSED);
}

/// `pieces`, which meet end to start, as one curve.
std::unique_ptr<ON_Curve> joined(std::vector<std::unique_ptr<ON_NurbsCurve>> pieces) {
    if (pieces.size() == 1) {
        return std::move(pieces.front());
    }
    auto poly = std::make_unique<ON_PolyCurve>(static_cast<int>(pieces.size()));
    for (std::unique_ptr<ON_NurbsCurve>& piece : pieces) {
        // The poly curve owns its pieces from here.
        poly->Append(piece.release());
    }
    return poly;
}

}  // namespace

std::vector<std::unique_ptr<ON_Curve>> curves_of(const TopoDS_Shape& shape,
                                                 core::Message& failure) {
    std::vector<std::unique_ptr<ON_Curve>> curves;
    const auto unmade = [&failure, &curves] {
        failure = core::phrase("Message", "has an edge whose curve cannot be made a NURBS curve");
        curves.clear();
        return std::move(curves);
    };
    for (TopExp_Explorer wires{shape, TopAbs_WIRE}; wires.More(); wires.Next()) {
        const TopoDS_Wire& wire = TopoDS::Wire(wires.Current());
        std::vector<std::unique_ptr<ON_NurbsCurve>> pieces;
        int edges = 0;
        for (TopExp_Explorer each{wire, TopAbs_EDGE}; each.More(); each.Next()) {
            edges += BRep_Tool::Degenerated(TopoDS::Edge(each.Current())) ? 0 : 1;
        }
        for (BRepTools_WireExplorer explorer{wire}; explorer.More(); explorer.Next()) {
            if (BRep_Tool::Degenerated(explorer.Current())) {
                continue;
            }
            std::unique_ptr<ON_NurbsCurve> piece = loose_curve(explorer.Current());
            if (piece == nullptr) {
                return unmade();
            }
            pieces.push_back(std::move(piece));
        }
        if (std::cmp_not_equal(pieces.size(), edges)) {
            failure = core::phrase("Message",
                                   "has a curve that branches, which no one Rhino curve follows");
            curves.clear();
            return curves;
        }
        if (!pieces.empty()) {
            curves.push_back(joined(std::move(pieces)));
        }
    }
    for (TopExp_Explorer edges{shape, TopAbs_EDGE, TopAbs_WIRE}; edges.More(); edges.Next()) {
        const TopoDS_Edge& edge = TopoDS::Edge(edges.Current());
        if (BRep_Tool::Degenerated(edge)) {
            continue;
        }
        std::unique_ptr<ON_NurbsCurve> piece = loose_curve(edge);
        if (piece == nullptr) {
            return unmade();
        }
        curves.push_back(std::move(piece));
    }
    if (curves.empty()) {
        failure = core::phrase("Message", "holds no face and no curve");
    }
    return curves;
}

}  // namespace lilivy::geometry::detail
