// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>

#include "lilivy/core/cutter.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/geometry/error.hpp"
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

}  // namespace lilivy::geometry
