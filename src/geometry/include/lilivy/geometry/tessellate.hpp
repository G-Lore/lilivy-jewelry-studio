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
/// surface; one that is not finite, or is below `kDeflectionFloor`
/// (tolerance.hpp), is rejected as `InvalidArgument`: a smaller one would
/// ask the kernel for unboundedly many triangles on a curved face. The result keeps every
/// `core::Mesh` guarantee: positions are in model space, with each face's placement applied, and
/// each triangle winds outward, with each face's orientation applied. Each
/// face has positions of its own, so normals do not blend across an edge; along a
/// crease inside one face, which a spline surface can hold, they do, which a view
/// shaded flat does not show (`render_mesh` keeps its two sides apart).
/// A face oriented internal or external (one a boolean can leave inside a
/// solid, or on its outside) bounds no outside, has no outward side, and is
/// left out.
///
/// More than twenty million triangles are refused as `InvalidArgument`.
///
/// The kernel keeps the triangulation on the shape (see `Shape`).
[[nodiscard]] std::expected<core::Mesh, GeometryError> tessellate(
    const Shape& shape, core::Millimetres deflection) noexcept;

}  // namespace lilivy::geometry
