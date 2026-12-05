// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: how its operations build their errors.

#include <cmath>
#include <expected>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry::detail {

/// An error of `kind`, ready to return from an operation.
[[nodiscard]] inline std::unexpected<GeometryError> fail(GeometryErrorKind kind,
                                                         std::string message) {
    return std::unexpected{GeometryError{.kind = kind, .message = std::move(message)}};
}

/// Whether `length` can be a size: positive, and neither infinite nor NaN.
[[nodiscard]] inline bool is_positive_length(core::Millimetres length) noexcept {
    return std::isfinite(length.value()) && length.value() > 0.0;
}

/// The error for a length `what` that `is_positive_length` refused.
[[nodiscard]] inline std::unexpected<GeometryError> not_positive(std::string_view what,
                                                                 core::Millimetres length) {
    auto message = std::format("{} must be positive and finite, not {}", what, length.value());
    return fail(GeometryErrorKind::InvalidArgument, std::move(message));
}

}  // namespace lilivy::geometry::detail
