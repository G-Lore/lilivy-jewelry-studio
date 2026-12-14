// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>

#include "lilivy/core/frame.hpp"
#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

// Rings are made the way a jeweller draws them: the finger runs along the
// world Y axis through the origin, so the front view (XZ) looks through
// the ring and shows it round; the ring's bottom, where a shank is
// thinnest, is at −Z and its top, where a head sits, at +Z.

/// The ring's rail: the circle of `size`'s inner circumference, about the
/// world Y axis through the origin, in the XZ plane. It starts at the
/// bottom (0, 0, −radius) and runs first toward −X.
[[nodiscard]] std::expected<Shape, GeometryError> make_ring_rail(
    const core::RingSize& size) noexcept;

/// `outline` as a closed wire of lines and arcs in `frame`: the point
/// (u, v) of the outline goes to `frame.place({u, v, 0})`, so u runs along
/// the frame's x and v along its y. An outline that does not close on its
/// start, has a point not finite or beyond `kModelingExtent`, a segment
/// shorter than `kModelingTolerance`, or an arc whose three points lie on
/// one line, is rejected as `InvalidArgument`.
[[nodiscard]] std::expected<Shape, GeometryError> make_profile(const core::ProfileOutline& outline,
                                                               const core::Frame& frame) noexcept;

/// The solid shank of a ring of `size`: `bottom` at the bottom of the
/// rail and `top` at the top, each with its inside edge on the rail, u
/// along the finger (world Y) and v out from it.
///
/// - The same outline at both: `bottom` turned a full turn about the Y
///   axis, a solid of revolution.
/// - Two outlines: a one-rail sweep (`sweep1`) round the rail through
///   `bottom`, the two sides and `top`, the profile at each side the mean
///   of the two, point by point. The two must be built alike, segment for
///   segment, a line where the other has a line and an arc where it has an
///   arc (two sizes of one `ProfileKind` usually are); else
///   `InvalidArgument`.
///
/// A `KernelFailure` if the kernel cannot make it or finds it invalid.
[[nodiscard]] std::expected<Shape, GeometryError> make_shank(
    const core::RingSize& size, const core::ProfileOutline& bottom,
    const core::ProfileOutline& top) noexcept;

}  // namespace lilivy::geometry
