// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <functional>
#include <optional>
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

/// Where a stone of a row meets a surface: the point, and the normal of the
/// face there. On a solid, the outward one, and no `sheet`; on a surface that
/// is no solid's, which has no outside, the one its face is turned to, and the
/// sheet the face is of, whose faces are all turned to one side.
struct Footing {
    Point3 point{};
    Vector3 normal{};
    std::optional<std::size_t> sheet;
};

/// The way each stone of a row faces, from its `footings`: on a solid, its
/// outward normal. The rest all face one side of their surface: the side the
/// curve lies on, whose `stations` the stones are at. Each normal is first
/// turned to agree with the one before it, as its sheet says if they are of
/// one, however sharp a fold is between them, else by the nearer of its two
/// ways. Then they take the side their stations stand off the surface to, on
/// average over the row; where the curve lies in the surface, the side its
/// stations stand off `middle`, the middle of its points, to; else the side
/// +Z is on. An average within `tolerance` is no side: a station on a chord
/// between samples sags off a curved surface by far less, however many
/// stations there are. As many footings as stations.
[[nodiscard]] std::vector<Vector3> row_normals(std::span<const Footing> footings,
                                               std::span<const Station> stations,
                                               const Point3& middle, Millimetres tolerance);

/// How near the girdles of two placed gems come: the least distance
/// between their girdle outlines (`girdle_outline`), each placed by its
/// gem's frame. The outlines are polygons, so a round girdle is measured
/// on the 64 sides about its circle.
[[nodiscard]] Millimetres girdle_gap(const Gem& first, const Gem& second);

}  // namespace lilivy::core
