// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: a closed solid built from planar faces
// (a gem's facets, a cutter's walls), with no sewing.

#include <TopoDS_Shape.hxx>

#include <string>
#include <string_view>

#include "lilivy/core/facets.hpp"

namespace lilivy::geometry::detail {

/// The solid `polyhedron` bounds, which must keep what `core::Polyhedron`
/// says: one planar face per face of it, facing out as it winds them.
///
/// Built, not sewn: each position becomes one kernel vertex and each edge
/// one kernel edge, shared by the two faces that meet there, so no
/// tolerance decides which edges are one. A null shape, with `failure`
/// saying which face and why, if a face encloses no area or the kernel
/// could not make it: "facet 3 of the gem has no area", from `face_noun`
/// and `solid_name`. (A plain shape, not an `expected`: the analyzer's
/// NewDelete check misreads the kernel's reference count in one, a false
/// positive.) Call it inside `guarded`.
[[nodiscard]] TopoDS_Shape polyhedron_solid(const core::Polyhedron& polyhedron,
                                            std::string_view face_noun, std::string_view solid_name,
                                            std::string& failure);

}  // namespace lilivy::geometry::detail
