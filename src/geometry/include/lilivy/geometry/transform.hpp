// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>

#include "lilivy/core/transform.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// `shape` placed by `placement`: moved, turned and scaled, as a new shape
/// with geometry of its own (copied, not shared with `shape`), so a scale
/// is exact rather than a placement on the old geometry.
///
/// Refused as `InvalidArgument` if any part of the result would lie further
/// from 0 on an axis than the modeling extent (ADR014) and than `shape`
/// already reaches, so that a shape made or imported past the extent can
/// still be brought back; as `KernelFailure` if the kernel cannot place it, or
/// its result is not a valid shape.
[[nodiscard]] std::expected<Shape, GeometryError> transform(
    const Shape& shape, const core::Transform& placement) noexcept;

}  // namespace lilivy::geometry
