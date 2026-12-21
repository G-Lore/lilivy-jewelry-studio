// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the geometry of an openNURBS face, its
// surface and its trims' parameter curves, given to the face and the
// edges that rhino_brep.cpp builds, and its vertices. A source of its
// own, and no kernel handle crosses out of it: the surface, each curve
// and each vertex's own record are made, given to a shape, and dropped
// here (rhino_brep.hpp says why).

#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Pnt.hxx>

#include <array>
#include <cstddef>
#include <string>

#include "rhino_include.hpp"

namespace lilivy::geometry::detail {

/// `point` placed by `placement`.
[[nodiscard]] gp_Pnt placed(const ON_Xform& placement, const ON_3dPoint& point);

/// `vertex` made a vertex at `point` within `tolerance`.
void make_vertex(TopoDS_Vertex& vertex, const gp_Pnt& point, double tolerance);

/// The terms of an affine map of a face's parameters to its surface's.
constexpr std::size_t kAffineTerms = 6;

/// How a point of a face's parameters (its trims') is a point of the
/// surface `make_face` gave it: by the affine map
/// `u = terms[0] + terms[1] s + terms[2] t`,
/// `v = terms[3] + terms[4] s + terms[5] t`, or, where `sampled`, only
/// through openNURBS.
struct SurfaceMap {
    std::array<double, kAffineTerms> terms{0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
    bool sampled = false;
};

/// `face` made a face of no edges on the surface of `on_face` placed by
/// `placement`, within `tolerance`: its NURBS form, with `placement`
/// applied to the control points, which is exact for any affine map; or a
/// plane where the surface is one and `placement` keeps angles. `map` set
/// to how the trims' parameters are that surface's. False, with `failure`
/// set, if the surface cannot be built.
[[nodiscard]] bool make_face(const ON_BrepFace& on_face, const ON_Xform& placement,
                             double tolerance, TopoDS_Face& face, SurfaceMap& map,
                             std::string& failure);

/// `edge` given the parameter curve of `trim`, a trim of `on_face`, on
/// `face`, which `make_face` made of it with `map`. False, with `failure`
/// set, if the curve cannot be made.
[[nodiscard]] bool add_trim_curve(const ON_BrepTrim& trim, const ON_BrepFace& on_face,
                                  const SurfaceMap& map, const TopoDS_Face& face,
                                  const TopoDS_Edge& edge, double tolerance, std::string& failure);

/// `edge`, a seam's, given both its parameter curves on `face`: `first`'s,
/// made again as `add_trim_curve` made it, and `second`'s, reversed and
/// parameterised over `first`'s domain, as it runs along the same edge the
/// other way. False, with `failure` set, if a curve cannot be made.
[[nodiscard]] bool add_seam_curves(const ON_BrepTrim& first, const ON_BrepTrim& second,
                                   const ON_BrepFace& on_face, const SurfaceMap& map,
                                   const TopoDS_Face& face, const TopoDS_Edge& edge,
                                   double tolerance, std::string& failure);

}  // namespace lilivy::geometry::detail
