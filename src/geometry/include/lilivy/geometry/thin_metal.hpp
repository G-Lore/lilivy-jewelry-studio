// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/cutter.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// The metal nobody can make thinner than, in millimetres: a layer of a
/// castable resin printed at its finest (docs/settings.md). Metal that
/// thin beside a seat is a fin that breaks in the wax, if it prints at all.
inline constexpr core::Millimetres kLeastMetal{0.025};

/// Metal that seats leave too thin.
struct ThinMetal {
    enum class Where : std::uint8_t {
        BetweenSeats,  ///< Between one seat and another.
        AtASide,       ///< Between a seat and the metal's own skin.
    };
    Where where;
    core::Millimetres thickness;
};

/// The thinnest metal that `seats`, cut into `metal`, leave between two of
/// them, or between one and the skin of `metal`: a side, the floor under it,
/// or a seat cut before; if it is thinner than `least`, and none if not.
/// `metal` is as it was before it was cut.
///
/// Looked for from points down each seat's axis (`Seat::hollow`; a seat with
/// fewer than two is not looked at), 72 ways round, and down at its floor
/// and any ledge: the metal behind the seat's wall, square to it, up to what
/// ends it. So a wall a little under `least` that is narrower than the 5° between two ways can be
/// missed, and what is seen is metal and not air.
///
/// Only walls count, whose two sides face each other within 30°. The edges
/// where a seat runs into another, or opens a side, thin out to nothing
/// within 0.3 mm and are not told of, but a fin that stands over the place
/// where two seats meet is.
///
/// `InvalidArgument` for a `metal` that is not solids only, `Cancelled` if
/// `interrupt` is stopped, and a `KernelFailure` if the kernel could not look
/// everywhere and nothing thin was seen elsewhere.
[[nodiscard]] std::expected<std::optional<ThinMetal>, GeometryError> thinnest_metal(
    const Shape& metal, std::span<const Seat> seats, core::Millimetres least,
    const Interrupt& interrupt) noexcept;

}  // namespace lilivy::geometry
