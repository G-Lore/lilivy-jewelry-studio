// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: openNURBS B-reps and curves made
// OpenCASCADE shapes, for the `.3dm` reader (rhino_reader.cpp). Four
// sources, none inlined into another: clang's analyzer, inlining kernel
// code into its caller, reports a release in `Standard_Transient` that
// never happens wherever a handle it cannot follow is dropped, and it
// does not follow a call into another source. rhino_nurbs.cpp makes a
// face's surface and parameter curves and a curve's shape, rhino_brep.cpp
// builds a face's topology on them, rhino_sew.cpp sews the faces, and the
// reader calls them.

#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <string>

#include "rhino_include.hpp"

namespace lilivy::geometry::detail {

/// The coarsest a tolerance from the file is taken, in millimetres, to sew
/// its faces or to hold a vertex: coarser would close gaps a jewel's
/// details are.
inline constexpr double kSewingCeiling = 0.1;

/// The shape of `brep` placed by `placement`, an affine map that is not
/// singular (a block instance's, times the file's unit scale): its faces,
/// sewn within `tolerance` (millimetres), and a solid, one per closed shell,
/// where the brep is solid and its faces close. Null, with `failure` set to
/// why (completing a sentence whose subject is the object), when it cannot
/// be built.
///
/// Each face is built on its surface's NURBS form, with `placement` applied
/// to the control points, which is exact for any affine map; a plane stays
/// a plane when `placement` keeps angles. Each trim is the face's
/// parameter curve for its edge, a singular one a degenerated edge, and a
/// seam's two trims one edge; the edges' curves in space are built from
/// them. Where a face's NURBS form is parameterised otherwise than the
/// face (a surface of revolution, whose angle the form does not follow),
/// points of its trims are mapped through openNURBS and a cubic passed
/// through them. Call it inside `guarded`: the kernel throws on what it
/// cannot build.
[[nodiscard]] TopoDS_Shape brep_shape(const ON_Brep& brep, const ON_Xform& placement,
                                      double tolerance, std::string& failure);

/// The face `on_face` of `brep`, placed by `placement`, as `brep_shape`
/// builds each: its loops wires of edges of its own, which only sewing
/// joins to its neighbours', and those edges' curves in space built from
/// their parameter curves. Not yet turned for `on_face.m_bRev`. Null, with
/// `failure` set, when it cannot be built. Call it inside `guarded`.
[[nodiscard]] TopoDS_Face brep_face(const ON_Brep& brep, const ON_BrepFace& on_face,
                                    const ON_Xform& placement, double tolerance,
                                    std::string& failure);

/// `curve` as a wire of one edge. Null, with `failure` set, when it cannot
/// be built. Call it inside `guarded`.
[[nodiscard]] TopoDS_Shape curve_shape(const ON_NurbsCurve& curve, std::string& failure);

}  // namespace lilivy::geometry::detail
