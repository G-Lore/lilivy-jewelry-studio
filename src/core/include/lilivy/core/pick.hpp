// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>

#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/core/wireframe.hpp"

namespace lilivy::core {

/// A half-line in world space: what a click in a view looks along
/// (`Camera::ray_at`). `direction` has unit length, so a distance along the
/// ray is a distance in millimetres.
struct Ray {
    Vec3 origin;
    Vec3 direction;
};

/// How far along `ray` it first meets a triangle of `mesh`: the nearest hit
/// in front of its origin, or none. Both sides of a triangle count, so a ray
/// from inside a closed mesh meets its far side. A triangle seen edge-on,
/// one with no area, and one with an index out of range are missed.
[[nodiscard]] std::optional<float> pick_mesh(const Ray& ray, const Mesh& mesh) noexcept;

/// How many pixels from (`x`, `y`) the nearest drawn segment of `line` lies,
/// in a view `width` × `height` pixels whose world-to-clip matrix is
/// `view_projection`. Pixels count from the top-left corner, as a widget's
/// do. Only what lies beyond the near clip plane counts, as only that is
/// drawn: a segment that crosses the plane is cut there, and one wholly
/// nearer is left out, as is everything of a line of fewer than two points.
/// With nothing left, the distance is infinite.
[[nodiscard]] float screen_distance(const Polyline& line, const Mat4& view_projection, float width,
                                    float height, float x, float y) noexcept;

}  // namespace lilivy::core
