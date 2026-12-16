// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <expected>
#include <numbers>
#include <span>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

// Pavé: stones packed close over a region of a surface, held by beads of
// metal raised between them. Where the stones and the beads go is laid out
// here, flat, in the plane of the region; the command casts each place onto
// the surface (ADR025). The defaults and their sources are in
// docs/settings.md.

/// The numbers a pavé is made from, in millimetres.
struct PaveValues {
    /// The diameter of the circle every stone's girdle fits in, about its
    /// centre: the stones are spaced as such circles.
    Millimetres stone;
    /// Between neighbouring stones' girdles.
    Millimetres gap;
    /// Between the region's edge and every stone's girdle.
    Millimetres margin;
    /// A bead's diameter.
    Millimetres bead;
    /// How far below the surface each stone's girdle lies.
    Millimetres depth;
};

/// A pavé's numbers, each within its range.
///
/// Valid by construction: `make` refuses values outside the ranges.
class PaveSpec final {
public:
    /// Stones from the smallest gem the library makes, 0.5 mm, to 5 mm
    /// long, as a halo's (the project's choice; docs/settings.md): the
    /// size typed, which `standard` checks.
    static constexpr double kStoneMinimum = 0.5;
    static constexpr double kStoneMaximum = 5.0;
    /// The widest circle a stone of that length fits in: its girdle lies
    /// in a box of its length and width, the width no longer, so that it
    /// reaches no further than half that box's diagonal. `make` takes a
    /// stone's circle from `kStoneMinimum` to this.
    static constexpr double kCircleMaximum = kStoneMaximum * std::numbers::sqrt2;
    /// The gap from 0 (girdles touching) to 2 mm, as a halo's.
    static constexpr double kGapMaximum = 2.0;
    /// The margin from 0 (girdles on the region's edge) to 5 mm.
    static constexpr double kMarginMaximum = 5.0;
    /// Beads from 0.2 mm to 2 mm across.
    static constexpr double kBeadMinimum = 0.2;
    static constexpr double kBeadMaximum = 2.0;
    /// The girdles from the surface (0) to 5 mm below it.
    static constexpr double kDepthMaximum = 5.0;

    /// `values`, if each is finite and within its range (bounds included).
    [[nodiscard]] static std::expected<PaveSpec, SettingError> make(
        const PaveValues& values) noexcept;

    /// The pavé of stones like `stone`, their girdles `gap` apart
    /// (docs/settings.md): spaced as the circle its girdle's outline fits
    /// in about its centre; a stone's gap from the region's edge too; each
    /// table level with the surface, the girdle as far below it as the
    /// stone's top stands above its girdle's centre; and beads that reach
    /// a twentieth of a stone over the girdles of the three stones about
    /// them (`bead_points`), within the bead's range. `OutOfRange` for a
    /// stone whose length is outside `kStoneMinimum` to `kStoneMaximum`
    /// (a 5 mm round's circle, a hair over 5 mm, is in range); refused as
    /// `make` refuses a gap. Not `noexcept`: it reads the stone's
    /// facets, which allocates.
    [[nodiscard]] static std::expected<PaveSpec, SettingError> standard(const Gem& stone,
                                                                        Millimetres gap);

    [[nodiscard]] const PaveValues& values() const noexcept { return values_; }

    /// How far apart neighbouring stones' centres are: a stone and a gap.
    [[nodiscard]] Millimetres pitch() const noexcept {
        return Millimetres{values_.stone.value() + values_.gap.value()};
    }

private:
    explicit constexpr PaveSpec(const PaveValues& values) noexcept : values_{values} {}

    PaveValues values_;
};

/// Where `spec`'s stones go in `region`, a closed outline in its own plane:
/// their centres, packed hexagonally, each a pitch from its neighbours,
/// rows a pitch apart along x and every other row moved along by half a
/// pitch; every centre inside the region and at least `margin` and half a
/// stone from its edge, so that no girdle comes nearer the edge than the
/// margin. Of the lattice's places in the plane, the one that takes the
/// most stones, its stones' mean nearest the middle of the region's
/// bounds among those that take as many (16 by 16 places across a pitch
/// and two rows, the first at the region's lower left, are tried). In
/// rows from the lowest y up, each from the lowest x. The outline may wind
/// either way and need not be convex. None for fewer than 3 points, or a
/// point that is not finite.
[[nodiscard]] std::vector<Point2> pave_points(const Outline& region, const PaveSpec& spec);

/// The least distance between the girdles of any two of `frames`, each
/// girdle taken as the circle `stone` across about its frame's origin in
/// its frame's x and y: how near two stones set there come. Infinite for
/// fewer than two frames.
[[nodiscard]] Millimetres least_gap(std::span<const Frame> frames, Millimetres stone);

/// Which of `frames` to keep, in their order, so that no two girdles,
/// each taken as the circle `stone` across about its frame's origin in its
/// frame's x and y, come nearer than `gap`: each frame in turn is kept if
/// its girdle keeps the gap from every one kept before it, else it is
/// dropped. Two whose centres are a stone and a gap apart or more keep it
/// whatever their tilt; two whose centres are nearer than a stone never
/// do. The gap is kept within a millionth of a millimetre. Their indices,
/// ascending. None for a stone that is not finite or not above 0, or a gap
/// that is not finite or below 0.
[[nodiscard]] std::vector<std::size_t> drop_crowded(std::span<const Frame> frames,
                                                    Millimetres stone, Millimetres gap);

/// Where the beads go among `stones`, centres in a region's plane packed
/// as `pave_points` packs them for `spec`: stones a pitch apart (within a
/// millionth of it) are neighbours. Each three stones that are all
/// neighbours of each other take a bead at their centroid, a pitch over √3
/// from each; each pair of neighbours with no such third on one side, at
/// the edge of the stones, takes a bead on that side where a third stone's
/// centroid would be, as far from the two. Centroids first, in the order
/// of their stones, then the edges' beads, in the order of theirs, each
/// edge's left side (counter-clockwise from the first stone to the second)
/// before its right.
[[nodiscard]] std::vector<Point2> bead_points(std::span<const Point2> stones, const PaveSpec& spec);

}  // namespace lilivy::core
