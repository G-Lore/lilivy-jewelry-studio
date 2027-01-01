// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <compare>
#include <cstdint>
#include <optional>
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

/// A point in a gem's girdle plane, in millimetres, in the gem's own
/// frame: `x` along its length, `y` across it, the origin at its centre.
struct Point2 {
    double x;
    double y;
};

/// A closed polygon in a gem's girdle plane, counter-clockwise seen from
/// the table's side; the last point joins the first.
struct Outline {
    std::vector<Point2> points;
};

/// The outline of `gem`'s girdle: the polygon its flat girdle facets make,
/// in its own frame, `length()` long along x and `width()` wide along y.
/// - Round brilliant: tangent to the circle of its diameter at 64 places.
/// - Oval: an ellipse. Cushion: a superellipse of exponent 4 (the project's
///   choice of a square with rounded corners and gently bowed sides).
/// - Marquise: two arcs meeting at the two points.
/// - Pear: a half circle of the width at −x, and two arcs tangent to it
///   meeting at the point at +x.
/// - Heart: a pear's two arcs from the point at +x, each ending on a lobe,
///   a circle of 0.3 widths (the project's choice) at −x, the lobes meeting
///   in the cleft on the x axis; the one outline that is not convex.
/// - Emerald and asscher: a rectangle with its corners cut at 45°, each cut
///   corner's leg along a side 0.14 widths for the emerald (the "corner
///   ratio" of 14 % of the patent `standard_proportions` cites, read as
///   that leg over the width) and 0.25 for the asscher (the project's
///   choice of the asscher's larger corners). Baguette and princess: a
///   rectangle. These are the girdle's sides themselves.
/// - Round and oval cabochon: 64 points on the circle or the ellipse of
///   its base, the first at +x; the stone's base is the curve itself.
///
/// A fancy's girdle facets are tangent to its curves: where a bezel, a
/// main or a hill between two of them touches the girdle; where the
/// outline is longest and widest, so that it is exactly the gem's length
/// and width; at both sides of every point and of the heart's cleft, which
/// stay sharp; and wherever the curve's normal has turned by another
/// 5.625°, unless one of those others is within half that.
[[nodiscard]] Outline girdle_outline(const Gem& gem);

/// A cabochon's dome, in its own frame: a spherical cap of a sphere
/// `radius` in radius, `height` high above its flat base, which is the
/// girdle plane z = 0 and the local origin its centre; the cap `width`
/// across, and stretched along x to `length` for an oval.
struct Dome {
    double length;
    double width;
    double height;
    double radius;
};

/// The dome of `gem`, or none if it is not a cabochon: `height` from its
/// dome angle, as `ProportionValues` says.
[[nodiscard]] std::optional<Dome> dome(const Gem& gem) noexcept;

/// The facets of `gem`, placed at its frame, in millimetres.
///
/// A fancy brilliant (oval, pear, marquise, cushion, heart) lays the
/// round's facets around `girdle_outline`. Its bezels and mains touch the
/// girdle along rays from a centre (the middle; the pear's and the heart's
/// round end's), every 45° once stretched to the outline's length and
/// width, and slope at the crown and pavilion angles square to the
/// outline there; a main on a point faces along x, one in the heart's
/// cleft as the lobe does. A star's tip lies on the bezels' ridge nearest
/// the share `star` of the way from the table's edge to the girdle,
/// which leaves no star steeper than the bezels; a lower half's tip lies on
/// the mains' ridge as far in as on a round as wide, deeper where that
/// keeps a lower half from being shallower than the mains (at the corners of
/// a long cushion it cannot, and some are, by less than a degree). Either
/// tip stays inside the girdle and on its own side of the keel. On a point,
/// the bezel passes through the tips of the stars beside it and the main
/// through those of the lower halves, as all of a round's do, which makes
/// both shallower than the crown and the pavilion angle; a long star's tip
/// stays high enough to leave the bezel its place and the girdle its
/// thickness. The table's height comes from the width. The heart is built
/// as two convex halves, each
/// clipped at the plane y = 0 through its point and its cleft, and joined
/// there: a facet of one half that lies in the same plane as its mirror
/// (the table, those on the point, a culet) is one face across the join,
/// and the table, notched at the cleft, is not convex.
///
/// A step cut (emerald, asscher, baguette, princess) is made by clipping
/// with planes parallel to the girdle's sides, ring by ring, the girdle
/// standing on its outline (`girdle_outline`): three crown steps of equal
/// width from the girdle to the table, and three pavilion steps of equal
/// width from the girdle to half the width in, where the pavilion's sides
/// meet in a keel along x (a point on a square). The outermost step of each
/// is at the proportions' angle, and each further in is shallower by the
/// cut's breaks: the AGS's common 7° and 7° on every crown and 11° and 7.5°
/// on the emerald's, asscher's and baguette's pavilion, as the patent
/// `standard_proportions` cites reports them; 6° and 6° on the
/// princess's, the project's choice. The princess's two inner pavilion
/// steps are its chevrons: on either side of each side's middle a facet
/// turned 10° toward that side's corner (the project's choice), through
/// the ring's corner. Its outer step is plain, so its girdle stays whole,
/// and reaches down past the outer chevrons on each side's middle: they
/// are small facets by the corners. The inner chevrons meet on the middle
/// down to the point, so that seen from below they make a chevron pointing
/// at the girdle. A culet above 0 is a flat along the keel, that share of
/// the width across; a princess's, cut by its turned chevrons, is an
/// octagon that share across its corners and 1 + tan 10° (1.18) times it
/// across each side's middle.
///
/// A cabochon has no facets: an empty polyhedron. `dome` describes it.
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
/// planar and, but for the heart's faces across its join, convex by
/// construction. A stone two of whose corners come closer than
/// `kCoincidence` without meeting is cut with its table, star, lower
/// halves and culet a few ten-thousandths smaller, and its mains turned as
/// little, so that they do not; a culet under 0.02 µm across is left out,
/// and a length under 0.01 µm more than the width is the width.
/// The girdle's thickness is where the
/// bezels and the mains meet it (at the eight places GIA measures it) and
/// where the upper and lower halves meet it between them; between those
/// points it is a little thinner, as a real girdle's scallops are. A fancy
/// brilliant's halves meet where the outline bulges as far past the line
/// from one main as past the line to the next, and over the edge of the
/// girdle if need be, so that they and the stars leave a quarter of its
/// thickness everywhere.
[[nodiscard]] Polyhedron facets(const Gem& gem);

/// The volume `polyhedron` encloses, in cubic millimetres, by the
/// divergence theorem: positive for faces wound as `Polyhedron` says. A
/// face of fewer than three positions adds nothing; an index past the
/// positions makes the volume NaN.
[[nodiscard]] double volume(const Polyhedron& polyhedron) noexcept;

/// The volume of `gem`, in cubic millimetres: its facets', or a cabochon's
/// spherical cap, π h (3 a² + h²) / 6 for a base a in radius and a dome h
/// high, × length / width for an oval, the cap stretched along x.
[[nodiscard]] double volume(const Gem& gem);

/// The weight of `gem` in carats, estimated from its volume: volume (mm³)
/// × specific gravity / 1000 gives grams, and a carat is 0.2 g.
[[nodiscard]] Carats estimate_carat(const Gem& gem);

}  // namespace lilivy::core
