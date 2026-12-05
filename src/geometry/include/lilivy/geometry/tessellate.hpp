// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// Triangulates `shape` for display.
///
/// `deflection` bounds the distance between the triangles and the true
/// surface; one that is not positive and finite is rejected as
/// `InvalidArgument`. The result keeps every `core::Mesh` guarantee:
/// positions are in model space, with each face's placement applied, and
/// each triangle winds outward, with each face's orientation applied. Each
/// face has positions of its own, so normals do not blend across an edge.
///
/// The kernel keeps the triangulation on the shape (see `Shape`).
[[nodiscard]] std::expected<core::Mesh, GeometryError> tessellate(
    const Shape& shape, core::Millimetres deflection) noexcept;

}  // namespace lilivy::geometry
