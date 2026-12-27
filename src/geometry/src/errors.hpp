// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: how its operations build their errors.

#include <cmath>
#include <expected>
#include <utility>

#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry::detail {

/// An error of `kind`, ready to return from an operation.
[[nodiscard]] inline std::unexpected<GeometryError> fail(GeometryErrorKind kind,
                                                         core::Message message) {
    return std::unexpected{GeometryError{.kind = kind, .message = std::move(message)}};
}

/// An error of `kind` that says `text`, a marked one, with `values` in its
/// places.
template <typename... Values>
[[nodiscard]] std::unexpected<GeometryError> fail(GeometryErrorKind kind,
                                                  core::TextFor<sizeof...(Values)> text,
                                                  const Values&... values) {
    return fail(kind, core::Message{text, values...});
}

/// Whether `length` can be a size: positive, and neither infinite nor NaN.
[[nodiscard]] inline bool is_positive_length(core::Millimetres length) noexcept {
    return std::isfinite(length.value()) && length.value() > 0.0;
}

/// The error for a length `what` that `is_positive_length` refused.
[[nodiscard]] inline std::unexpected<GeometryError> not_positive(const core::Message& what,
                                                                 core::Millimetres length) {
    return fail(GeometryErrorKind::InvalidArgument,
                core::marked("Message", "%1 must be positive and finite, not %2"), what,
                length.value());
}

}  // namespace lilivy::geometry::detail
