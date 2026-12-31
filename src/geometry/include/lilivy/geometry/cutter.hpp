// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <span>
#include <vector>

#include "lilivy/core/cutter.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// The cutting solid of `gem` made to `spec`: the shape a seat for the
/// stone takes out of the metal, which `boolean_difference` subtracts. A
/// plain solid, placed at the gem's frame, with no link back to the gem
/// (ADR013): a gem moved later leaves its cutter where it was.
///
/// The round brilliant's and the cabochons' is their profile
/// (`core::cutter_profile`) turned about the stone's axis, so that its
/// walls are the kernel's exact cylinders, cones and planes; the oval
/// cabochon's is the same parts with its profile stretched along x to its
/// length, made as elliptic prisms for its wall and its hole, fused, its
/// faces planes and elliptic cylinders. Every other cut's is built through
/// its sections (`core::cutter_sections`) from flat faces only, as a
/// faceted gem is: the top and bottom sections, and between each two
/// sections a wall per side, one flat face, as each section is the one
/// above it scaled about the stone's axis: exactly the ruled cutter the
/// sections describe. Never a smooth loft, which would bulge past them,
/// nor ruled spline faces. A `KernelFailure` if the
/// kernel cannot make it or finds it invalid; a gem and a spec that exist
/// have nothing to refuse beforehand.
[[nodiscard]] std::expected<Shape, GeometryError> make_cutter(
    const core::Gem& gem, const core::CutterSpec& spec) noexcept;

/// A seat to cut: its cutter, and points well inside the cutter, which the
/// seat leaves open: down the stone's axis for one from `make_seat`.
struct Seat {
    Shape cutter;
    std::vector<core::Point3> hollow;
};

/// The seat of `gem` made to `spec`: its cutter (`make_cutter`), refused as
/// that is, and points down the stone's axis from the cutter's top to its
/// bottom, 0.1 mm apart or less. Not the girdle's middle alone: a stone set
/// with its girdle level with the metal has that on the metal's surface,
/// where it is open whether the seat is cut or not.
[[nodiscard]] std::expected<Seat, GeometryError> make_seat(const core::Gem& gem,
                                                           const core::CutterSpec& spec) noexcept;

/// `metal` with `seats`, one or more, cut into it: what `boolean_difference`
/// leaves of it. A seat that misses the metal takes nothing.
///
/// Seats may run into each other, as a pavé's closer than 0.1 mm do. The
/// kernel may then lose some and call what it leaves valid (ADR034), so the
/// points of every seat are looked at, and the seats cut again another way,
/// one after another at the last, until all are open. A `KernelFailure`
/// that says so if they never are. Stopped and refused as
/// `boolean_difference` is.
///
/// They are cut exactly first (`Contact::Exact`), and within the modeling
/// tolerance only if that fails or leaves one shut. Metal left between two
/// seats, or between a seat and a side of the metal, stays, however thin.
[[nodiscard]] std::expected<Shape, GeometryError> cut_seats(const Shape& metal,
                                                            std::span<const Seat> seats,
                                                            const Interrupt& interrupt) noexcept;

}  // namespace lilivy::geometry
