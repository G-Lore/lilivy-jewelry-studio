// SPDX-License-Identifier: GPL-3.0-or-later
#include "rhino_brep.hpp"

#include <BRepLib.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <deque>
#include <map>
#include <memory>
#include <string>

#include "rhino_include.hpp"
#include "rhino_nurbs.hpp"

namespace lilivy::geometry::detail {

namespace {

/// The first edge of a seam, kept for its second trim: by its place in
/// `FaceParts::edges`, and the trim that made it.
struct Seam {
    std::size_t edge = 0;
    const ON_BrepTrim* first = nullptr;
    /// Whether its second trim has given it its second parameter curve.
    bool closed = false;
};

/// The most `placement`, an affine map, lengthens a unit length along an
/// axis: the longest image of a unit axis (a vector, which the map's
/// translation does not move).
double stretch_of(const ON_Xform& placement) {
    double longest = 0.0;
    for (const ON_3dVector& axis :
         std::array{ON_3dVector::XAxis, ON_3dVector::YAxis, ON_3dVector::ZAxis}) {
        longest = std::max(longest, (placement * axis).Length());
    }
    return longest;
}

/// What one face is built from, and everything made of it. Each vertex,
/// edge and wire is made in its place here, which lives on the heap, and
/// lent by reference: never made in a local and copied out, since clang's
/// analyzer, not counting OpenCASCADE's references, takes a kernel object
/// whose local copy is dropped for freed memory used again. The surface
/// and the parameter curves never come here at all (rhino_nurbs.hpp).
struct FaceParts {
    const ON_Brep* brep = nullptr;
    const ON_BrepFace* on_face = nullptr;
    ON_Xform placement;
    double tolerance = 0.0;
    /// The most `placement` lengthens a length along an axis.
    double stretch = 1.0;
    SurfaceMap map;
    TopoDS_Face face;
    /// By the brep's vertex index.
    std::map<int, TopoDS_Vertex> vertices;
    std::deque<TopoDS_Edge> edges;
    std::deque<TopoDS_Wire> wires;
    /// The seams waiting for their second trim, by the brep's edge index.
    std::map<int, Seam> seams;
    BRep_Builder builder;
};

/// The brep's vertex `index`, placed, made once for the face. Null if the
/// brep holds no such point.
const TopoDS_Vertex* vertex_of(FaceParts& parts, int index) {
    const ON_Brep& brep = *parts.brep;
    if (index < 0 || index >= brep.m_V.Count()) {
        return nullptr;
    }
    if (const auto known = parts.vertices.find(index); known != parts.vertices.end()) {
        return &known->second;
    }
    const ON_BrepVertex& on_vertex = brep.m_V[index];
    if (!on_vertex.point.IsValid()) {
        return nullptr;
    }
    // The file's own tolerance, in its units and before the placement, held
    // between the import's and the ceiling.
    const double own = on_vertex.m_tolerance * parts.stretch;
    const double most = std::max(parts.tolerance, kSewingCeiling);
    TopoDS_Vertex& made = parts.vertices[index];
    make_vertex(made, placed(parts.placement, on_vertex.point),
                std::isfinite(own) ? std::clamp(own, parts.tolerance, most) : parts.tolerance);
    return &made;
}

/// The edge of `trim`, a new one of the face's own; for a seam's second
/// trim, the seam's edge given its second parameter curve, turned to run
/// as the trim does. Null, with `failure` set, if it cannot be made.
const TopoDS_Edge* edge_of(FaceParts& parts, const ON_BrepTrim& trim, std::string& failure) {
    const bool seam = trim.m_type == ON_BrepTrim::seam;
    if (const auto first = parts.seams.find(trim.m_ei);
        seam && first != parts.seams.end() && !first->second.closed) {
        Seam& open = first->second;
        if (!add_seam_curves(*open.first, trim, *parts.on_face, parts.map, parts.face,
                             parts.edges[open.edge], parts.tolerance, failure)) {
            return nullptr;
        }
        open.closed = true;
        TopoDS_Edge& reversed = parts.edges.emplace_back(parts.edges[open.edge]);
        reversed.Reverse();
        return &reversed;
    }
    const TopoDS_Vertex* const start = vertex_of(parts, trim.m_vi[0]);
    const TopoDS_Vertex* const end = vertex_of(parts, trim.m_vi[1]);
    if (start == nullptr || end == nullptr) {
        failure = "has a trim whose ends are not points";
        return nullptr;
    }
    TopoDS_Edge& edge = parts.edges.emplace_back();
    parts.builder.MakeEdge(edge);
    if (!add_trim_curve(trim, *parts.on_face, parts.map, parts.face, edge, parts.tolerance,
                        failure)) {
        return nullptr;
    }
    const ON_Interval along = trim.Domain();
    parts.builder.Add(edge, start->Oriented(TopAbs_FORWARD));
    parts.builder.Add(edge, end->Oriented(TopAbs_REVERSED));
    parts.builder.Range(edge, along[0], along[1]);
    if (trim.m_type == ON_BrepTrim::singular) {
        parts.builder.Degenerated(edge, true);
    }
    if (seam) {
        parts.seams.try_emplace(
            trim.m_ei, Seam{.edge = parts.edges.size() - 1, .first = &trim, .closed = false});
    }
    return &edge;
}

/// `loop` made a wire of the face. False, with `failure` set, if it cannot
/// be built.
bool add_loop(FaceParts& parts, const ON_BrepLoop& loop, std::string& failure) {
    const ON_Brep& brep = *parts.brep;
    TopoDS_Wire& wire = parts.wires.emplace_back();
    parts.builder.MakeWire(wire);
    for (int place = 0; place < loop.m_ti.Count(); ++place) {
        const int trim_index = loop.m_ti[place];
        if (trim_index < 0 || trim_index >= brep.m_T.Count()) {
            failure = "has a loop with a trim it does not hold";
            return false;
        }
        const TopoDS_Edge* const edge = edge_of(parts, brep.m_T[trim_index], failure);
        if (edge == nullptr) {
            return false;
        }
        parts.builder.Add(wire, *edge);
    }
    wire.Closed(BRep_Tool::IsClosed(wire));
    parts.builder.Add(parts.face, wire);
    return true;
}

/// Each edge's curve in space, from its parameter curve on `face`; a
/// degenerated edge has none, and BRepLib refuses to make one. False if one
/// cannot be made.
bool build_curves(const TopoDS_Face& face) {
    for (TopExp_Explorer explorer{face, TopAbs_EDGE}; explorer.More(); explorer.Next()) {
        const TopoDS_Edge& edge = TopoDS::Edge(explorer.Current());
        if (!BRep_Tool::Degenerated(edge) && !BRepLib::BuildCurve3d(edge)) {
            return false;
        }
    }
    return true;
}

}  // namespace

TopoDS_Face brep_face(const ON_Brep& brep, const ON_BrepFace& on_face, const ON_Xform& placement,
                      double tolerance, std::string& failure) {
    const auto held = std::make_unique<FaceParts>();
    FaceParts& parts = *held;
    parts.brep = &brep;
    parts.on_face = &on_face;
    parts.placement = placement;
    parts.tolerance = tolerance;
    parts.stretch = stretch_of(placement);
    if (!make_face(on_face, placement, tolerance, parts.face, parts.map, failure)) {
        return {};
    }
    for (int at = 0; at < on_face.m_li.Count(); ++at) {
        const int loop_index = on_face.m_li[at];
        if (loop_index < 0 || loop_index >= brep.m_L.Count()) {
            failure = "has a face with a loop it does not hold";
            return {};
        }
        const ON_BrepLoop& loop = brep.m_L[loop_index];
        if (loop.m_type == ON_BrepLoop::ptonsrf || loop.m_type == ON_BrepLoop::crvonsrf) {
            continue;  // A point or a curve on the face, not a boundary.
        }
        if (!add_loop(parts, loop, failure)) {
            return {};
        }
    }
    if (!build_curves(parts.face)) {
        failure = "has a face whose edges cannot be followed in space";
        return {};
    }
    return parts.face;
}

}  // namespace lilivy::geometry::detail
