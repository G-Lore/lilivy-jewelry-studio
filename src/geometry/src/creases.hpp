// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the mesh of a face parted along the lines
// where the face's surface folds, for a render (render_mesh.cpp).

#include <TopoDS_Shape.hxx>

#include <cstddef>

#include "lilivy/geometry/interrupt.hpp"

namespace lilivy::geometry::detail {

/// Parts the triangulation kept on each face of `shape`, a meshed copy of the
/// caller's own, along each fold of the face's surface: a line along which
/// one parameter of the surface stays the same and its normal turns at once by
/// more than a degree somewhere, as where a polyline drawn as one spline is
/// extruded. A triangle across the line becomes two or three, and each side
/// has nodes of its own on the line, whose parameters are a hair to that
/// side, so that the surface's normal there is the side's. A turn of less is
/// one the file's maker meant to be smooth: a degree is the angle Rhino takes
/// two surfaces for tangent at, unless told otherwise.
///
/// No node moves and no triangle is left out: a new node lies on the surface,
/// and none is added on the face's own border, where the next face has the
/// same nodes and no more. A triangle with a side there that crosses the line
/// so still crosses it, as in the kernel's mesh.
///
/// The shape is not cut: the kernel's ways to divide a face at its folds were
/// tried, and each loses or repeats metal on some solids with no error
/// (#179). Its edges' polygons no longer fit the triangulation. A face whose
/// parting would take the shape past `cap` triangles is left as it is, so that
/// no render is refused for it, and so are those left once `interrupt` is
/// stopped. Call it inside `guarded`.
void part_at_creases(const TopoDS_Shape& shape, std::size_t cap, const Interrupt& interrupt);

}  // namespace lilivy::geometry::detail
