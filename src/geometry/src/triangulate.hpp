// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the triangulation behind `tessellate`,
// for every operation that meshes a shape (tessellate.cpp).

#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <cstddef>
#include <expected>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"

namespace lilivy::geometry::detail {

/// The kernel's own angular deflection, in radians: what `triangulate`
/// takes when given none.
inline constexpr double kKernelAngularDeflection = 0.5;

/// Whether `face` is part of its shape's skin: its orientation within the
/// shape is forward or reversed. One oriented internal or external has no
/// outward side, and a mesh leaves it out.
[[nodiscard]] bool bounds_an_outside(const TopoDS_Face& face);

/// Appends to `mesh` the triangulation the kernel keeps on `face`, in model
/// space and wound outward: its nodes, in the kernel's order, then its
/// triangles. Fills no normals. A `KernelFailure` for a face that has no
/// triangulation, or once the positions would pass what an index holds.
[[nodiscard]] std::expected<void, GeometryError> append_face(const TopoDS_Face& face,
                                                             core::Mesh& mesh);

/// Fills `mesh.normals`: at each position, the mean of the right-hand
/// normals of the triangles that use it, weighted by their area; zero where
/// no triangle with an area does.
void compute_normals(core::Mesh& mesh);

/// The most triangles `triangulate` gives: more than any screen is drawn, and
/// about a gigabyte. A face that a shape names many times is meshed once, but
/// appended each time.
inline constexpr std::size_t kTriangleCap = 20'000'000;

/// Meshes `shape` to within `deflection`, and to `angular` radians between
/// the normals at neighbouring nodes of a curved face, and returns its
/// triangles, with the guarantees `tessellate` documents. The kernel keeps
/// the triangulation on the shape's faces, and the polygons of their edges
/// on it with them. More than `kTriangleCap` triangles are refused, counted
/// before they are gathered. `Cancelled` once `interrupt` is stopped, which
/// the kernel polls between faces and inside them, and reports to.
///
/// It calls the kernel unguarded: run it inside `detail::guarded`.
[[nodiscard]] std::expected<core::Mesh, GeometryError> triangulate(
    const TopoDS_Shape& shape, core::Millimetres deflection,
    double angular = kKernelAngularDeflection, const Interrupt& interrupt = Interrupt::never());

}  // namespace lilivy::geometry::detail
