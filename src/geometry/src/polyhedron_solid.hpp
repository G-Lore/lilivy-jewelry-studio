// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: B-reps built from planar faces with no
// sewing: a closed solid (a gem's facets, a cutter's walls), and the bodies
// of a triangle mesh (an imported mesh's shells).

#include <TopoDS_Shape.hxx>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/mesh.hpp"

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

/// One body of a triangle mesh: the shells that bound it, each the indices
/// of its triangles in the mesh. A closed body's first shell is its outside
/// and any others are cavities in it, wound inward; an open body has one
/// shell, which does not close.
struct MeshBody {
    std::vector<std::vector<std::uint32_t>> shells;
    bool closed = false;
};

/// The B-rep of `bodies`, triangles of `mesh` (whose indices are in range):
/// one planar face per triangle, built as `polyhedron_solid` builds them,
/// each position one kernel vertex and each edge one kernel edge for every
/// face that meets there. A closed body becomes a solid of its shells, an
/// open one a free shell; one body is that shape, several a compound of
/// them. A null shape, with `failure` naming the triangle ("triangle 3 of
/// the mesh has no area", from `solid_name`), if a triangle encloses no
/// area or the kernel could not make it, or if there is no body. Call it
/// inside `guarded`.
[[nodiscard]] TopoDS_Shape polyhedron_shape(const core::Mesh& mesh,
                                            std::span<const MeshBody> bodies,
                                            std::string_view solid_name, std::string& failure);

}  // namespace lilivy::geometry::detail
