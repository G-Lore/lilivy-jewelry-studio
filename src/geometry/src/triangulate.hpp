// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the triangulation behind `tessellate`,
// for every operation that meshes a shape (tessellate.cpp).

#include <TopoDS_Shape.hxx>

#include <expected>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry::detail {

/// The kernel's own angular deflection, in radians: what `triangulate`
/// takes when given none.
inline constexpr double kKernelAngularDeflection = 0.5;

/// Meshes `shape` to within `deflection`, and to `angular` radians between
/// the normals at neighbouring nodes of a curved face, and returns its
/// triangles, with the guarantees `tessellate` documents. The kernel keeps
/// the triangulation on the shape's faces, and the polygons of their edges
/// on it with them.
///
/// It calls the kernel unguarded: run it inside `detail::guarded`.
[[nodiscard]] std::expected<core::Mesh, GeometryError> triangulate(
    const TopoDS_Shape& shape, core::Millimetres deflection,
    double angular = kKernelAngularDeflection);

}  // namespace lilivy::geometry::detail
