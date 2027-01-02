// SPDX-License-Identifier: GPL-3.0-or-later
// A face of a shape as a face of an openNURBS B-rep, with its loops and
// trims, for the `.3dm` writer: a source of its own (rhino_out_parts.hpp
// says why).
#include <BRepTools.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <BRep_Tool.hxx>
#include <Geom2d_Curve.hxx>
#include <Standard_Handle.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Iterator.hxx>
#include <TopoDS_Wire.hxx>

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

#include "lilivy/core/message.hpp"
#include "rhino_include.hpp"
#include "rhino_out_parts.hpp"

namespace lilivy::geometry::detail {

namespace {

/// A trim of a loop being made: its curve on the face, running as the
/// trim does, and the B-rep's edge it runs along (-1 for a pole) and
/// vertices it runs between.
struct Piece {
    std::unique_ptr<ON_NurbsCurve> curve;
    int edge = -1;
    bool reversed = false;
    std::array<int, 2> ends{-1, -1};
};

/// Whether `end`, where a trim of the face on `surface` ends, and `start`,
/// where the next one starts, are one point to the kernel: within `tolerance`
/// of each other in space, and so is the surface halfway between them. At a
/// pole two far parameters are one point, and so is all between them; where
/// a surface closes, the two sides of its seam are one too, but halfway is on
/// the far side of it.
bool meet(const ON_Surface& surface, const ON_3dPoint& end, const ON_3dPoint& start,
          double tolerance) {
    const ON_3dPoint middle = 0.5 * (end + start);
    const ON_3dPoint there = surface.PointAt(end.x, end.y);
    return there.DistanceTo(surface.PointAt(start.x, start.y)) <= tolerance &&
           there.DistanceTo(surface.PointAt(middle.x, middle.y)) <= tolerance;
}

/// How far apart two trims of `brep` may meet: each ends within its edge's
/// tolerance of the edge, and the edge within its vertex's of the vertex.
double reach(const ON_Brep& brep, const Piece& ending, const Piece& starting) {
    const auto of_edge = [&brep](const Piece& piece) {
        return piece.edge >= 0 ? brep.m_E[piece.edge].m_tolerance : 0.0;
    };
    constexpr double kBoth = 2.0;
    return of_edge(ending) + of_edge(starting) + (kBoth * brep.m_V[ending.ends[1]].m_tolerance);
}

/// Puts the end of each of `loop`'s curves on the start of the next,
/// halfway between the two, before any is a trim, whose box is taken
/// from its curve as it is made: openNURBS asks for them to meet to
/// within 1e-10 in the parameters of the face, which is on `surface`, closer
/// than the kernel holds them. False if two do not `meet`: to join them would
/// move a trim off its edge, which openNURBS lets pass when it is a few
/// microns.
bool close_loop(const ON_Brep& brep, const ON_Surface& surface, std::vector<Piece>& loop) {
    for (std::size_t at = 0; at < loop.size(); ++at) {
        const Piece& next = loop[(at + 1) % loop.size()];
        ON_NurbsCurve& ending = *loop[at].curve;
        ON_NurbsCurve& starting = *next.curve;
        const ON_3dPoint end = ending.PointAtEnd();
        const ON_3dPoint start = starting.PointAtStart();
        const ON_3dPoint meeting = 0.5 * (end + start);
        if (!meet(surface, end, start, reach(brep, loop[at], next)) ||
            !ending.SetEndPoint(meeting) || !starting.SetStartPoint(meeting)) {
            return false;
        }
    }
    return true;
}

/// The pieces of `wire`, a wire of `face` (turned forward), in its order.
/// Empty, with `failure` set, if one cannot be made.
std::vector<Piece> pieces_of(const Parts& parts, const TopoDS_Face& face, const TopoDS_Wire& wire,
                             core::Message& failure) {
    const ON_Brep& brep = *parts.brep;
    std::vector<Piece> pieces;
    for (BRepTools_WireExplorer explorer{wire, face}; explorer.More(); explorer.Next()) {
        const TopoDS_Edge& edge = explorer.Current();
        double from = 0.0;
        double to = 0.0;
        const opencascade::handle<Geom2d_Curve> curve =
            BRep_Tool::CurveOnSurface(edge, face, from, to);
        // A trim runs as its edge does in the loop.
        Piece& piece = pieces.emplace_back();
        piece.reversed = edge.Orientation() == TopAbs_REVERSED;
        piece.curve = curve.IsNull() ? nullptr : trim_curve(curve, from, to, piece.reversed);
        if (piece.curve == nullptr) {
            failure = core::phrase(
                "Message", "has an edge whose curve on a face cannot be made a NURBS curve");
            return {};
        }
        piece.edge = parts.edge_at[static_cast<std::size_t>(parts.edges.FindIndex(edge))];
        if (piece.edge >= 0) {
            const ON_BrepEdge& along = brep.m_E[piece.edge];
            piece.ends = piece.reversed ? std::array{along.m_vi[1], along.m_vi[0]}
                                        : std::array{along.m_vi[0], along.m_vi[1]};
        } else {
            const int pole = vertex_index(parts, TopExp::FirstVertex(edge));
            piece.ends = {pole, pole};
        }
    }
    if (pieces.empty()) {
        failure = core::phrase("Message", "has a face boundary of no edge");
    }
    return pieces;
}

/// `wire`, a wire of `face` (turned forward), as a loop of the B-rep's
/// face `face_index`. False, with `failure` set, if it cannot be made.
bool add_loop(Parts& parts, int face_index, const TopoDS_Face& face, const TopoDS_Wire& wire,
              bool outer, core::Message& failure) {
    std::vector<Piece> pieces = pieces_of(parts, face, wire, failure);
    if (pieces.empty()) {
        return false;
    }
    // Each trim ends at the vertex the next starts at, and `close_loop` joins
    // their curves where those meet already, to within the kernel's tolerance.
    for (std::size_t at = 0; at < pieces.size(); ++at) {
        if (pieces[at].ends[1] != pieces[(at + 1) % pieces.size()].ends[0]) {
            failure = core::phrase("Message", "has a face boundary that does not close");
            return false;
        }
    }
    if (!close_loop(*parts.brep, *parts.brep->m_S[parts.brep->m_F[face_index].m_si], pieces)) {
        failure = core::phrase("Message", "has a face boundary whose edges cannot be made to meet");
        return false;
    }
    ON_Brep& brep = *parts.brep;
    const int loop_index =
        brep.NewLoop(outer ? ON_BrepLoop::outer : ON_BrepLoop::inner, brep.m_F[face_index])
            .m_loop_index;
    for (Piece& piece : pieces) {
        // The B-rep owns its curves from here.
        const int curve_index = brep.AddTrimCurve(piece.curve.release());
        if (piece.edge >= 0) {
            brep.NewTrim(brep.m_E[piece.edge], piece.reversed, brep.m_L[loop_index], curve_index);
            continue;
        }
        // A degenerated edge: a pole, along a side of the surface.
        const ON_Surface::ISO iso =
            brep.m_S[brep.m_F[face_index].m_si]->IsIsoparametric(*brep.m_C2[curve_index]);
        if (iso != ON_Surface::N_iso && iso != ON_Surface::S_iso && iso != ON_Surface::E_iso &&
            iso != ON_Surface::W_iso) {
            failure = core::phrase("Message",
                                   "has a degenerated edge that is not along a side of its face");
            return false;
        }
        brep.NewSingularTrim(brep.m_V[piece.ends[0]], brep.m_L[loop_index], iso, curve_index);
    }
    return true;
}

}  // namespace

/// `oriented`, a face of the shape turned as it is there, as a face of
/// the B-rep. False, with `failure` set, if it cannot be made.
bool add_face(Parts& parts, const TopoDS_Face& oriented, core::Message& failure) {
    ON_Brep& brep = *parts.brep;
    // Its parameter curves are followed on the face turned forward, where
    // each wire runs with the face on its left, as openNURBS's loops do.
    const TopoDS_Face face = TopoDS::Face(oriented.Oriented(TopAbs_FORWARD));
    std::unique_ptr<ON_NurbsSurface> surface = face_surface(face);
    if (surface == nullptr) {
        failure =
            core::phrase("Message", "has a face whose surface cannot be made a NURBS surface");
        return false;
    }
    ON_BrepFace& made = brep.NewFace(brep.AddSurface(surface.release()));
    made.m_bRev = oriented.Orientation() == TopAbs_REVERSED;
    const int face_index = made.m_face_index;
    const TopoDS_Wire outer = BRepTools::OuterWire(face);
    if (outer.IsNull()) {
        failure = core::phrase("Message", "has a face with no boundary");
        return false;
    }
    if (!add_loop(parts, face_index, face, outer, true, failure)) {
        return false;
    }
    for (TopoDS_Iterator wires{face}; wires.More(); wires.Next()) {
        if (wires.Value().ShapeType() == TopAbs_WIRE && !wires.Value().IsSame(outer) &&
            !add_loop(parts, face_index, face, TopoDS::Wire(wires.Value()), false, failure)) {
            return false;
        }
    }
    return true;
}

}  // namespace lilivy::geometry::detail
