// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>
#include <vector>

#include "lilivy/core/mesh.hpp"

namespace lilivy::core {

/// A line through points in model space, in order: what an edge of a shape
/// becomes for display. One point or none draws nothing.
struct Polyline {
    std::vector<Point3> points;
};

/// The edges of a shape for display, one polyline per edge.
///
/// A polyline's index is the edge's id: the geometry layer numbers a shape's
/// edges and keeps that numbering here, so an edge with nothing to draw (a
/// seam, a degenerated edge) keeps its index with an empty polyline.
struct Wireframe {
    std::vector<Polyline> edges;
};

/// The smallest box holding every point of `wireframe`, or no box when it
/// has no points (as `bounds` of a `Mesh`).
[[nodiscard]] std::optional<Aabb> bounds(const Wireframe& wireframe) noexcept;

}  // namespace lilivy::core
