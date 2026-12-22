// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::render {

// What a renderer must know of a metal or a gem, beyond what `core` keeps
// for the bench. Every value's source, or that it is the project's choice,
// is in docs/rendering.md.

/// A colour as a renderer computes with it: linear light, not the encoded
/// values of a screen, in the sRGB primaries. Each channel is in [0, 1].
struct LinearRgb {
    double r;
    double g;
    double b;
};

/// The Abbe number of `material`, V = (n − 1) / (n_F − n_C): how little it
/// spreads colours, the form in which Blender takes dispersion. Diamond's
/// is about 55.
///
/// Worked out from `core::GemMaterialFacts`: gemmology quotes the B–G
/// interval, so Cauchy's formula, n(λ) = A + B/λ², carries it to the F and
/// C lines. Its index stands for n_d, the yellow line a refractometer uses.
[[nodiscard]] double abbe_number(core::GemMaterial material) noexcept;

/// The colour polished `alloy` reflects, seen face on. Representative: an
/// alloy of one name differs from one refiner to the next.
[[nodiscard]] LinearRgb metal_colour(core::Alloy alloy) noexcept;

/// How a gem colours the light that crosses it: white light comes out
/// `transmitted` after `depth` of stone. Beer and Lambert's law gives any
/// other depth, so a larger stone is darker.
struct Absorption {
    /// Each channel is above 0, so that its logarithm is finite; all three
    /// are 1 for a colourless stone.
    LinearRgb transmitted;
    /// Positive.
    core::Millimetres depth;
};

/// How `material` colours light, as its best-known colour in jewellery: a
/// sapphire is blue, a topaz light blue. Representative, as an alloy's
/// colour is.
[[nodiscard]] Absorption absorption(core::GemMaterial material) noexcept;

}  // namespace lilivy::render
