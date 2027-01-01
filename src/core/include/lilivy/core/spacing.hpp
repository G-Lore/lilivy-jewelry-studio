// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>
#include <span>
#include <vector>

#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

// Stones in a row: where along a line their centres go, and how far apart
// two placed stones' girdles are. A row along a curve (`gems along`), a
// halo's ring and a pavé row are spaced by the same arithmetic.

/// A stone's place on a line: its centre, on the line, and the line's
/// direction there, of unit length, the way the line runs.
struct Station {
    Point3 at;
    Vector3 tangent;
};

/// Where stones `stone` long along the line go on the polyline `points`,
/// in its order, their girdles `gap` apart: consecutive centres are
/// `stone + gap` apart as the crow flies (a chord, not a length along the
/// line), so that round stones on a bend keep the gap where they come
/// nearest. Each centre lies on the polyline, and its tangent is the
/// direction of the segment it lies on.
///
/// Open, the first centre is `stone / 2` from the first point as the crow
/// flies, and every stone has that much line still ahead of its centre:
/// as many as fit, from the start, none if one does not. Closed (the last
/// point joins the first), the first centre is the first point, and the
/// count is the largest whose equal chords round the loop are no shorter
/// than `stone + gap`: the gaps are evened out, each `gap` or more. A loop
/// that takes fewer than two stones takes none.
///
/// A point that repeats the one before it (or, closed, the last the first)
/// is passed over. None for a stone that is not finite or not longer than
/// 0, a gap that is not finite or below 0, or a point that is not finite.
///
/// A loop that takes none of the counts tried, one that crosses itself, say,
/// can take long to search. `stopped` is asked before each walk round it: once
/// it says true, the search ends with none.
[[nodiscard]] std::vector<Station> space_along(std::span<const Point3> points, bool closed,
                                               Millimetres stone, Millimetres gap,
                                               const std::function<bool()>& stopped);

/// As above, and never stopped.
[[nodiscard]] std::vector<Station> space_along(std::span<const Point3> points, bool closed,
                                               Millimetres stone, Millimetres gap);

/// How near the girdles of two placed gems come: the least distance
/// between their girdle outlines (`girdle_outline`), each placed by its
/// gem's frame. The outlines are polygons, so a round girdle is measured
/// on the 64 sides about its circle.
[[nodiscard]] Millimetres girdle_gap(const Gem& first, const Gem& second);

}  // namespace lilivy::core
