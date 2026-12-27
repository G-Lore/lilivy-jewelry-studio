// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

#include "lilivy/core/message.hpp"

namespace lilivy::geometry {

/// What kind of failure a geometry operation reports.
enum class GeometryErrorKind : std::uint8_t {
    InvalidArgument,  ///< An input was rejected before the kernel was called.
    KernelFailure,    ///< The kernel threw, or reported that it could not finish.
    Cancelled,        ///< A stop was requested through the operation's `Interrupt`.
};

/// Why a geometry operation failed. Every operation of this layer returns
/// one of these instead of throwing: no kernel exception leaves the layer.
struct GeometryError {
    GeometryErrorKind kind = GeometryErrorKind::InvalidArgument;
    /// For a person to read, in their language (`core::Message`); not stable,
    /// not for matching.
    core::Message message;
};

}  // namespace lilivy::geometry
