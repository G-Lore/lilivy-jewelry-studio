// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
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
///   its right-hand normal points outward.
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

}  // namespace lilivy::core
