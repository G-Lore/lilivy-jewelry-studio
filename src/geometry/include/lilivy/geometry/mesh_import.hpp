// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <expected>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// The most triangles a mesh that does not close may have: such a mesh is
/// sewn, one face per triangle, and sewing's cost grows with the count
/// (ADR016 gives the measured times). A closed mesh is built without
/// sewing and is not bound by it.
inline constexpr std::size_t kStlSewCap = 50'000;

/// The most open edges of a mesh that may run along one line, within the
/// tolerance, for it to be sewn: two do where a T-junction is closed. The
/// time the kernel takes to choose which to join doubles, or worse, with
/// each one more (#148).
inline constexpr std::size_t kMostSewnAlongALine = 10;

/// What `shape_from_mesh` did with a mesh, for the user to be told.
struct MeshImportReport {
    /// The triangles the mesh has.
    std::size_t triangles = 0;
    /// Those left out: with no area once welded, or met before.
    std::size_t dropped = 0;
    /// Those turned over, in a mesh that closes, to wind as the rest of their
    /// shell does.
    std::size_t turned = 0;
    /// The shells of the welded mesh: sets of triangles joined edge to edge.
    std::size_t shells = 0;
    /// The bodies that were united into another, which they overlap.
    std::size_t united = 0;
    /// The edges, once welded, that only one triangle uses: the rims of the
    /// holes in the mesh.
    std::size_t boundary_edges = 0;
    /// Whether the triangles were sewn, because the mesh does not close.
    bool sewn = false;
};

/// A mesh made a shape, and what was done to make it.
struct MeshShape {
    Shape shape;
    MeshImportReport report;
};

/// How `shape_from_mesh` treats a mesh.
struct MeshImportOptions {
    /// Whether bodies that overlap are united into one solid, else
    /// kept as solids that share a volume.
    bool unite_overlaps = true;
};

/// The B-rep of `mesh`, an imported triangle mesh, named `source` in every
/// error (a file name): one planar face per triangle (ADR016, ADR027).
///
/// The mesh is welded within `kModelingTolerance` (`core::weld`); a
/// triangle whose corners are then not three points (two within the
/// tolerance, or all in a line) is left out, and so is one met before, in
/// any corner order. When every edge is then used by two triangles, the
/// mesh closes: in each of its shells, the triangles that wind against the
/// rest are turned over, the fewer to the way of the more, and the shell is
/// checked by Manifold, which refuses one that cannot be made to wind one way
/// (its surface has one side only), naming it. The shells are then sorted
/// by how they nest: each is inside the smallest shell whose box holds its
/// box and which winds around a point just inside each of up to eight of
/// its triangles, spread over them. A shell facing inward just inside one facing
/// outward is a cavity of that one's body; any other shell is the outside
/// of a body of its own, and if it faces inward the part is taken as inside
/// out there: it and every shell within it are turned over. Bodies that
/// overlap, pair by pair (they share more volume than a skin of the
/// tolerance over the smaller's outside), are united, each group of them
/// on its own, unless `options` says not to; bodies that only touch stay
/// apart. The topology is then built directly, each edge shared by its two
/// faces, one solid per body. When edges remain that one triangle uses,
/// the triangles are sewn as they were before Manifold, within the
/// tolerance, and made solids where the shells close: refused for more
/// than `kStlSewCap` triangles, or more than `kMostSewnAlongALine` open edges
/// along one line.
///
/// Refused as `InvalidArgument`: a mesh with no triangle, or none with an
/// area; a corner that is not finite or is further than `kImportReach` from
/// 0; an index past the positions; an edge, once welded, of more than two
/// triangles, which no manifold surface has (two closed shells touching
/// along an edge are refused so). `Cancelled` once `interrupt` is stopped,
/// which is polled between the steps and inside the long ones.
[[nodiscard]] std::expected<MeshShape, GeometryError> shape_from_mesh(
    const core::Mesh& mesh, const core::Message& source, const MeshImportOptions& options,
    const Interrupt& interrupt) noexcept;

}  // namespace lilivy::geometry
