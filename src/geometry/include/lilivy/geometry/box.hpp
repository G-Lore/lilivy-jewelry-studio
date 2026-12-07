// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// A solid box with one corner at the origin and the opposite corner at
/// (`size_x`, `size_y`, `size_z`).
///
/// A side that is not finite, is shorter than `kModelingTolerance` or is
/// longer than `kModelingExtent` (tolerance.hpp) is rejected as
/// `InvalidArgument` before the kernel is called.
[[nodiscard]] std::expected<Shape, GeometryError> make_box(core::Millimetres size_x,
                                                           core::Millimetres size_y,
                                                           core::Millimetres size_z) noexcept;

}  // namespace lilivy::geometry
