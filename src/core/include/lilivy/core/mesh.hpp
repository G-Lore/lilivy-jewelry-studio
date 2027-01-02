// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace lilivy::core {

/// A point in model space, in millimetres.
struct Point3 {
    double x;
    double y;
    double z;
};

/// A direction or a displacement in model space, in millimetres: what an
/// axis, a normal or a move is, beside the points it starts from.
struct Vector3 {
    double x;
    double y;
    double z;
};

/// A direction in single precision, the form a GPU vertex buffer takes.
struct Vec3f {
    float x;
    float y;
    float z;
};

/// An axis-aligned bounding box: `min` is component-wise no greater than
/// `max`.
struct Aabb {
    Point3 min;
    Point3 max;
};

/// A triangle mesh: what the kernel's shapes become for display.
///
/// A plain data carrier, filled by the geometry layer's tessellation, which
/// guarantees what follows; code that builds a `Mesh` by hand must keep it
/// too:
/// - `normals` is either empty or holds one normal per position, of unit
///   length, or zero where no triangle with an area uses the position;
/// - every index in `triangles` is below `positions.size()`;
/// - each triangle winds counter-clockwise seen from outside the solid, so
///   its right-hand normal points outward; one of a surface that bounds no solid
///   winds as the surface does.
struct Mesh {
    std::vector<Point3> positions;
    std::vector<Vec3f> normals;
    std::vector<std::array<std::uint32_t, 3>> triangles;
};

/// The smallest box holding every position of `mesh`, or no box when the
/// mesh has no positions: an empty mesh has no extent, and an inverted
/// "empty box" would be a valid-looking value every caller had to test for.
[[nodiscard]] std::optional<Aabb> bounds(const Mesh& mesh) noexcept;

/// An edge between two positions of a mesh, by index, the lower one first.
using MeshEdge = std::array<std::uint32_t, 2>;

/// The edges of `mesh` that only one triangle uses, sorted, each once.
///
/// Tessellation gives every face positions of its own, so these are the
/// borders of the faces (and the rim of any open surface), never the
/// diagonals inside one: the lines a CAD view draws over the shading. A
/// triangle that repeats an index has no edges.
[[nodiscard]] std::vector<MeshEdge> boundary_edges(const Mesh& mesh);

/// `mesh` with every position that lies within `tolerance` of one kept
/// before it made that one: the form in which the faces of a solid, each
/// meshed with positions of its own, share their edges and can be checked
/// for closure (`mesh_closure`).
///
/// Positions are taken in order; each joins the first kept position within
/// `tolerance` of it (a distance, not a grid: two positions closer than it
/// are never kept apart by a cell border), else is kept itself. The kept
/// positions stay in the order first met. A triangle that names one
/// position twice once welded has no area and is left out; the others keep
/// their winding. The result has no normals: a welded position stands for
/// several faces', whose normals differ across an edge. A `tolerance` that
/// is not positive and finite joins only equal positions, and a position
/// that is not finite joins none.
[[nodiscard]] Mesh weld(const Mesh& mesh, double tolerance);

/// How far a mesh is from bounding a volume, edge by edge, by index: an
/// edge one triangle uses is on a boundary (a hole), and one that more than
/// two use is not manifold (a fin, or two solids touching along it). A
/// closed, manifold mesh has neither.
struct MeshClosure {
    std::size_t boundary_edges = 0;
    std::size_t non_manifold_edges = 0;
};

/// Counts the boundary and the non-manifold edges of `mesh` (see
/// `MeshClosure`), by index. Weld a tessellation first (`weld`): unwelded,
/// each face has positions of its own, and every edge between two faces
/// counts as two boundary edges. A triangle that repeats an index has no
/// edges, as in `boundary_edges`.
[[nodiscard]] MeshClosure mesh_closure(const Mesh& mesh);

/// The volume `mesh` encloses, in cubic millimetres: the sum, over its
/// triangles, of the signed volumes of the tetrahedra each makes with the
/// origin. Positive for a closed mesh wound outward, as tessellation winds
/// it; for an open one, a number with no meaning.
[[nodiscard]] double volume(const Mesh& mesh) noexcept;

}  // namespace lilivy::core
