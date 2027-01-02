// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: OpenCASCADE shapes made openNURBS
// B-reps and curves, for the `.3dm` writer (rhino_writer.cpp). The reverse
// of rhino_brep.hpp, in sources of their own (rhino_out_parts.hpp) for the
// same reason: clang's analyzer, inlining kernel code into its caller,
// reports a release in `Standard_Transient` that never happens wherever a
// handle it cannot follow is dropped, and it does not follow a call into
// another source.

#include <TopoDS_Shape.hxx>

#include <memory>
#include <vector>

#include "lilivy/core/message.hpp"
#include "rhino_include.hpp"

namespace lilivy::geometry::detail {

/// The faces of `shape` as one openNURBS B-rep: the shape made NURBS
/// (`BRepBuilderAPI_NurbsConvert`, on a copy of its geometry), then a
/// vertex for each of its vertices, an edge of a NURBS curve for each edge
/// that is not degenerated, and a face of a NURBS surface for each face,
/// turned as the face is in the shape. Each of a face's wires is a loop,
/// its outer one first, of a trim for each edge in the wire, on the
/// edge's parameter curve, which runs as the edge does in the wire: a seam
/// is two trims of one edge, a degenerated edge a singular trim. Each
/// curve's ends are put exactly on its vertices, and each trim's on the
/// next one's start, which openNURBS asks for and the kernel holds only to
/// within a tolerance. The kernel's tolerances are kept; the trim types
/// and openNURBS's own tolerances and boxes are set. Not checked: the
/// caller asks openNURBS (`ON_Brep::IsValid`). Null, with `failure` set to
/// why (completing a sentence whose subject is the object), when it
/// cannot be built. Call it inside `guarded`: the kernel throws on what it
/// cannot convert.
[[nodiscard]] std::unique_ptr<ON_Brep> brep_of(const TopoDS_Shape& shape, core::Message& failure);

/// The second half of `brep_of`, for `nurbs`, a shape whose curves and
/// surfaces are NURBS already: what it makes of the kernel's conversion,
/// which mends some of what it is given, can be tested without it. Refused
/// also where two parameter curves that share a vertex are further apart on
/// their face than the tolerances of their edges and the vertex. Call it inside
/// `guarded`.
[[nodiscard]] std::unique_ptr<ON_Brep> brep_of_nurbs(const TopoDS_Shape& nurbs,
                                                     core::Message& failure);

/// The curves of `shape`, which has no face: one for each wire, in the
/// wire's order, and one for each edge outside a wire, degenerated edges
/// left out. A curve of one edge is a NURBS curve, of several a poly
/// curve; each edge runs as it does in its wire, and its ends are put
/// exactly on its vertices, so that the pieces of a poly curve meet. Empty,
/// with `failure` set, when a curve cannot be made, or when there is none.
/// Call it inside `guarded`.
[[nodiscard]] std::vector<std::unique_ptr<ON_Curve>> curves_of(const TopoDS_Shape& shape,
                                                               core::Message& failure);

}  // namespace lilivy::geometry::detail
