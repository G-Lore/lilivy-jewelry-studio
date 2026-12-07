// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <compare>
#include <cstdint>
#include <expected>
#include <span>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// Names an edge of one shape: its index in that shape's `display` edges
/// (`core::Wireframe`), which is the kernel's numbering of the shape's
/// edges. An id is valid for that shape value only (ADR013): any operation
/// that makes a new shape numbers its edges afresh.
class EdgeId final {
public:
    constexpr explicit EdgeId(std::uint32_t value) noexcept : value_{value} {}

    [[nodiscard]] constexpr std::uint32_t value() const noexcept { return value_; }

    friend constexpr auto operator<=>(const EdgeId& lhs, const EdgeId& rhs) noexcept = default;

private:
    std::uint32_t value_;
};

// Fillets and chamfers: each makes a new shape from a solid, with the given
// edges rounded or bevelled, and leaves the solid as it was.
//
// The shape must be solids only, as for the booleans; any other is refused
// as `InvalidArgument`. So is an empty list of edges, an id that is not
// below the shape's edge count, and an edge with nothing drawn for it (a
// seam, or a degenerated edge, which `display` leaves empty); an edge named
// twice counts once. The size must be from `kModelingTolerance` to
// `kModelingExtent` (tolerance.hpp). When the kernel cannot make the
// result, as for a radius that does not fit the faces beside an edge, it is
// a `KernelFailure`, naming the first edge it failed at when it says which;
// and so is a result the kernel finds invalid.
//
// The kernel runs on the calling thread.

/// `solid` with every one of `edges` rounded to `radius`.
[[nodiscard]] std::expected<Shape, GeometryError> fillet(const Shape& solid,
                                                         std::span<const EdgeId> edges,
                                                         core::Millimetres radius) noexcept;

/// `solid` with every one of `edges` bevelled `distance` back along both
/// faces beside it.
[[nodiscard]] std::expected<Shape, GeometryError> chamfer(const Shape& solid,
                                                          std::span<const EdgeId> edges,
                                                          core::Millimetres distance) noexcept;

}  // namespace lilivy::geometry
