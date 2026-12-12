// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <compare>
#include <cstdint>
#include <vector>

#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"

namespace lilivy::core {

/// Core's coincidence constant, in millimetres: two points of a gem's
/// facets closer than this are one vertex. `core` cannot see the geometry
/// layer's modeling tolerance, so it keeps its own, a thousandth of a
/// micrometre, far below any facet a jeweller cuts.
inline constexpr double kCoincidence = 1e-6;

/// A weight in carats, 0.2 g each, the unit a gem is weighed in.
///
/// Strong type, as `Grams` is: a gem's weight never goes where a metal's
/// grams or a length is expected. Ordering only, for the same reason as a
/// length's.
class Carats final {
public:
    constexpr explicit Carats(double value) noexcept : value_{value} {}

    [[nodiscard]] constexpr double value() const noexcept { return value_; }

    friend constexpr auto operator<=>(const Carats& lhs, const Carats& rhs) noexcept = default;
    friend constexpr bool operator==(const Carats& lhs, const Carats& rhs) = delete;

private:
    double value_;
};

/// A closed polyhedron with planar faces: a faceted gem's surface.
///
/// A plain data carrier. What `facets` returns keeps what follows; code
/// that builds one by hand must keep it too:
/// - every index in `faces` is below `positions.size()`, and no two
///   positions are within `kCoincidence` of each other;
/// - each face is a polygon of three or more distinct positions, in
///   order, counter-clockwise seen from outside, lying in one plane;
/// - every edge is used by exactly two faces, once in each direction.
struct Polyhedron {
    std::vector<Point3> positions;
    std::vector<std::vector<std::uint32_t>> faces;
};

/// The facets of `gem`, placed at its frame, in millimetres.
///
/// A round brilliant has 57 facets: the table, 8 bezels, 8 stars and 16
/// upper halves on the crown; 8 mains and 16 lower halves on the pavilion
/// (and a culet, the 58th, when its proportion is above 0). The girdle is
/// 64 flat facets, tangent to the circle of the gem's diameter. The local
/// origin is the centre of the girdle, half way through its thickness, and
/// the table faces the frame's `z`; a bezel and a main face along the
/// frame's `x`.
///
/// Built by clipping a box with the facets' planes, so every face is
/// planar and convex by construction. The girdle's thickness is where the
/// bezels and the mains meet it (at the eight places GIA measures it) and
/// where the upper and lower halves meet it between them; between those
/// points it is a little thinner, as a real girdle's scallops are.
[[nodiscard]] Polyhedron facets(const Gem& gem);

/// The volume `polyhedron` encloses, in cubic millimetres, by the
/// divergence theorem: positive for faces wound as `Polyhedron` says. A
/// face of fewer than three positions adds nothing; an index past the
/// positions makes the volume NaN.
[[nodiscard]] double volume(const Polyhedron& polyhedron) noexcept;

/// The weight of `gem` in carats, estimated from its facets: volume
/// (mm³) × specific gravity / 1000 gives grams, and a carat is 0.2 g.
[[nodiscard]] Carats estimate_carat(const Gem& gem);

}  // namespace lilivy::core
