// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>

#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

/// Why a gem, its size or its proportions could not be made.
enum class GemError : std::uint8_t {
    NotFinite,       ///< A value given, or a placement's result, is infinite or NaN.
    SizeOutOfRange,  ///< A length or a width is outside 0.5 to 30 mm.
    Ratio,  ///< The length is below the width, or the cut takes one diameter, or is too long.
    ProportionsOutOfRange,  ///< A proportion is outside what the cut's layout holds.
    Malformed,              ///< The text is not a size: `6.5` or `7x5`.
};

/// Every cut of the gem library, each of which can be made: the round
/// brilliant, the five fancy brilliants (oval to heart), the four step cuts
/// (emerald to princess) and the two cabochons.
enum class Cut : std::uint8_t {
    RoundBrilliant,
    Oval,
    Pear,
    Marquise,
    Cushion,
    Heart,
    Emerald,
    Asscher,
    Baguette,
    Princess,
    RoundCabochon,
    OvalCabochon,
};

/// What the library says of a cut: its name in a command and in a document
/// file (`round`), which is never translated.
struct CutFacts {
    Cut cut;
    std::string_view key;
};

/// Every cut, in enum order.
inline constexpr std::array kCuts{
    CutFacts{.cut = Cut::RoundBrilliant, .key = "round"},
    CutFacts{.cut = Cut::Oval, .key = "oval"},
    CutFacts{.cut = Cut::Pear, .key = "pear"},
    CutFacts{.cut = Cut::Marquise, .key = "marquise"},
    CutFacts{.cut = Cut::Cushion, .key = "cushion"},
    CutFacts{.cut = Cut::Heart, .key = "heart"},
    CutFacts{.cut = Cut::Emerald, .key = "emerald"},
    CutFacts{.cut = Cut::Asscher, .key = "asscher"},
    CutFacts{.cut = Cut::Baguette, .key = "baguette"},
    CutFacts{.cut = Cut::Princess, .key = "princess"},
    CutFacts{.cut = Cut::RoundCabochon, .key = "round-cabochon"},
    CutFacts{.cut = Cut::OvalCabochon, .key = "oval-cabochon"},
};

/// What the table says of `cut`.
[[nodiscard]] const CutFacts& facts(Cut cut) noexcept;

/// The cut whose key is `key` (`round`), letters in either case; none if
/// no cut has it.
[[nodiscard]] std::optional<Cut> parse_cut(std::string_view key) noexcept;

/// How a cut is made, which says what its proportions mean.
enum class CutFamily : std::uint8_t {
    Brilliant,  ///< Round, oval, pear, marquise, cushion, heart: facets round a centre.
    Step,       ///< Emerald, asscher, baguette, princess: steps along the girdle's sides.
    Cabochon,   ///< Round and oval cabochons: a smooth dome on a flat base.
};

/// The family `cut` belongs to.
[[nodiscard]] CutFamily family(Cut cut) noexcept;

/// Whether `cut` takes one diameter only, its length and width the same:
/// the round brilliant and the round cabochon.
[[nodiscard]] bool takes_one_diameter(Cut cut) noexcept;

/// How big a gem is across its girdle: one diameter, or a length and a
/// width, each 0.5 to 30 mm, the length no shorter than the width.
///
/// Valid by construction: the factories refuse anything else.
class GemSize final {
public:
    static constexpr double kMinimum = 0.5;   ///< The smallest length or width, in mm.
    static constexpr double kMaximum = 30.0;  ///< The largest length or width, in mm.

    /// The size of a stone `diameter` across.
    [[nodiscard]] static std::expected<GemSize, GemError> diameter(Millimetres diameter) noexcept;

    /// The size of a stone `length` long and `width` wide.
    [[nodiscard]] static std::expected<GemSize, GemError> length_width(Millimetres length,
                                                                       Millimetres width) noexcept;

    [[nodiscard]] Millimetres length() const noexcept { return length_; }
    [[nodiscard]] Millimetres width() const noexcept { return width_; }

    /// Whether the size was given as one diameter.
    [[nodiscard]] bool is_diameter() const noexcept { return is_diameter_; }

private:
    GemSize(Millimetres length, Millimetres width, bool is_diameter) noexcept
        : length_{length}, width_{width}, is_diameter_{is_diameter} {}

    Millimetres length_;
    Millimetres width_;
    bool is_diameter_;
};

/// `text` as a gem size: a diameter (`6.5`), or a length and a width with
/// an `x` between them, in either case (`7x5`, `7X5`), in millimetres,
/// with no spaces and no unit. `Malformed` if it is neither,
/// `SizeOutOfRange` or `Ratio` as `GemSize`'s factories refuse.
[[nodiscard]] std::expected<GemSize, GemError> parse_gem_size(std::string_view text) noexcept;

/// The numbers a cut's proportions are given by. What each means depends
/// on the cut's family; a number a family has no use for is 0.
///
/// A brilliant's: every fraction is of the girdle's diameter (a fancy
/// brilliant's width), except the star length, which is of the distance
/// from the table's edge to the girdle, and the lower-half length, which is
/// of the distance from the girdle to the axis (to the culet, as GIA
/// reports it, when the culet is pointed).
///
/// A step cut's: `table` is the table's width over the stone's;
/// `crown_angle` and `pavilion_angle` are the angles of the outermost
/// crown and pavilion steps, those that meet the girdle (each step further
/// in is shallower by the cut's breaks, `facets.hpp`); `girdle` and
/// `culet` are fractions of the width, the culet the width of a flat along
/// the keel (a princess's across its corners, `facets.hpp`). No star, no
/// lower half.
///
/// A cabochon's: `crown_angle` is the dome's angle to its flat base where
/// they meet, across the width, which gives the dome's height: a dome
/// `crown_angle` steep at its edge is tan(`crown_angle` / 2) / 2 widths
/// high. Every other number is 0: no table, no girdle, and a base at 0°.
struct ProportionValues {
    /// The table's width across its corners.
    double table;
    /// The bezel facets' angle to the girdle plane.
    Degrees crown_angle;
    /// The pavilion main facets' angle to the girdle plane.
    Degrees pavilion_angle;
    /// The girdle's thickness where the bezels and the mains meet it.
    double girdle;
    /// How far a star facet reaches from the table toward the girdle.
    double star;
    /// How far a lower-half facet reaches from the girdle toward the culet.
    double lower_half;
    /// The culet facet's width across its corners; 0 for a pointed culet.
    double culet;
};

/// A cut's proportions, within the ranges its family's layout is known to
/// hold (each range's every corner is tested, a cabochon's as a solid
/// too), and the family they are of.
///
/// Valid by construction: `make` refuses values outside the ranges.
class Proportions final {
public:
    // A brilliant's ranges.
    static constexpr double kTableMinimum = 0.50;
    static constexpr double kTableMaximum = 0.66;
    static constexpr double kCrownAngleMinimum = 25.0;
    static constexpr double kCrownAngleMaximum = 40.0;
    static constexpr double kPavilionAngleMinimum = 38.0;
    static constexpr double kPavilionAngleMaximum = 43.0;
    /// No knife-edge girdle: between the places the girdle is measured, the
    /// halves' scallops thin it by 1.7 % of the diameter at the standard
    /// proportions and by up to 2.2 % at the ranges' corners (tested), so a
    /// thinner girdle would lose whole girdle facets. 2.5 % is also where
    /// GIA Facetware's estimates begin (see `standard_proportions`).
    static constexpr double kGirdleMinimum = 0.025;
    static constexpr double kGirdleMaximum = 0.08;
    static constexpr double kStarMinimum = 0.40;
    static constexpr double kStarMaximum = 0.65;
    static constexpr double kLowerHalfMinimum = 0.65;
    static constexpr double kLowerHalfMaximum = 0.90;
    static constexpr double kCuletMaximum = 0.05;

    // A step cut's ranges; its culet's is a brilliant's. The table from the
    // 55 % of the patent `standard_proportions` cites to 70 %, the most
    // the trade sources give; the steps' angles from the patent's least
    // crown main (28°) and pavilion main (43°) to the steepest crown it
    // gives (45°) and a pavilion past the AGS's common 54°; a girdle from 1
    // to 5 %: a step cut's girdle has no scallops to keep whole.
    static constexpr double kStepTableMinimum = 0.55;
    static constexpr double kStepTableMaximum = 0.70;
    static constexpr double kStepCrownAngleMinimum = 28.0;
    static constexpr double kStepCrownAngleMaximum = 45.0;
    static constexpr double kStepPavilionAngleMinimum = 43.0;
    static constexpr double kStepPavilionAngleMaximum = 60.0;
    static constexpr double kStepGirdleMinimum = 0.01;
    static constexpr double kStepGirdleMaximum = 0.05;

    // A cabochon's dome angle: 25° is a dome 0.11 widths high, 90° a half
    // sphere, 0.5 widths, the highest a spherical cap on its base can be.
    static constexpr double kDomeAngleMinimum = 25.0;
    static constexpr double kDomeAngleMaximum = 90.0;

    /// A brilliant's `values`, if each is within its range (bounds
    /// included; the culet from 0, a pointed culet).
    [[nodiscard]] static std::expected<Proportions, GemError> make(
        const ProportionValues& values) noexcept;

    /// `values` for a cut of `family`, if each is within that family's
    /// ranges and every number the family has no use for is 0.
    [[nodiscard]] static std::expected<Proportions, GemError> make(
        CutFamily family, const ProportionValues& values) noexcept;

    [[nodiscard]] CutFamily family() const noexcept { return family_; }
    [[nodiscard]] const ProportionValues& values() const noexcept { return values_; }

private:
    constexpr Proportions(CutFamily family, const ProportionValues& values) noexcept
        : family_{family}, values_{values} {}

    friend Proportions standard_proportions(Cut cut) noexcept;

    CutFamily family_;
    ProportionValues values_;
};

/// The proportions a cut is made with unless others are given. The five
/// fancy brilliants (oval, pear, marquise, cushion, heart) take the round
/// brilliant's, as fractions of their width: GIA
/// grades no fancy cut's proportions ("GIA does not grade the overall
/// proportions of fancy cut diamonds": GIA 4Cs, "Holiday Buying Guide Part
/// 5: Tips for Purchasing Fancy Cut Diamonds", 2013,
/// https://4cs.gia.edu/en-us/blog/purchasing-fancy-shaped-diamonds-holiday-buying-guide),
/// so the project keeps one cited set for every brilliant. The round
/// brilliant's, with their sources:
/// - Crown angle 34.5° and pavilion angle 40.75°: M. Tolkowsky, *Diamond
///   Design*, London, E. & F. N. Spon, 1919 (34°30′ and 40°45′; web
///   edition https://www.folds.net/diamond_design/).
/// - Table 56 %: Tolkowsky's 53 % assumed a knife-edge girdle; a girdle of
///   some thickness raises the table that suits those angles (PriceScope,
///   "Tolkowsky Diamond Cut Ideal Proportions", 57 % for a thin to medium
///   girdle, https://www.pricescope.com/wiki/diamonds/tolkowsky-ideal-cut-diamond),
///   and 56 % is the modern table the project chose.
/// - Girdle 3.0 %, measured, as GIA measures it, at the eight places the
///   bezels and the mains meet it (GIA, "GIA Facetware Help",
///   https://www.gia.edu/facetware-help): a medium girdle, just above the
///   2.5 % from which GIA Facetware estimates a cut grade.
/// - Star 50 % and lower half 80 %: GIA's measures, reported to the
///   nearest 5 % (GIA Facetware Help, above); 50 % and 80 % are the commonest
///   values on graded stones (PriceScope, "What does star length and lower
///   half mean",
///   https://www.pricescope.com/community/threads/what-does-star-length-and-lower-half-mean.46173),
///   and lower halves of 75-80 % are recommended (Whiteflash, "Facets: The
///   Lower Halves", https://whiteflash.com/diamond-education/facets-the-lower-halves).
/// - Culet none (pointed), as a modern brilliant is cut.
///
/// The emerald, asscher and baguette take one set, the AGS's common emerald
/// cut as B. S. Gavin, "Emerald-cut diamond method", US patent 11478052
/// B1, 2022 (https://patents.google.com/patent/US11478052), reports it:
/// crown steps of 35°, 28° and 21° and pavilion steps of 54°, 43° and
/// 35.5° ("common crown breaks of 7-7 and common pavilion breaks of
/// 11-7.5"; the patent's example rounds the last to 36°), a
/// table of 60 %, the top of the patent's 55-60 %, and a girdle of 2 %,
/// inside its "greater than 0 up to about 3 percent". Blue Nile's asscher
/// table of 60-68 % holds it too ("Ideal Diamond Proportions",
/// https://www.bluenile.com/blog/diamonds-jewelry/ideal-diamond-proportions).
///
/// The princess takes a table of 65 %, the commonest StoneAlgo reports
/// ("Tips for Selecting a Princess Cut Diamond",
/// https://www.stonealgo.com/blog/tips-selecting-princess-cut-diamond/,
/// 60-69 %), the emerald's crown and pavilion angles, and a girdle of 2 %:
/// with its chevrons (`facets.hpp`) the stone is then 73.2 % of its width
/// deep, near StoneAlgo's commonest depth, 72.7 %.
///
/// A cabochon's dome is 70° at its edge, 0.35 widths high: Skyjems'
/// "medium dome", "roughly equal to one-third to one-half the width"
/// ("Cabochon", https://skyjems.ca/pages/encyclopedia-cabochon).
[[nodiscard]] Proportions standard_proportions(Cut cut) noexcept;

/// The length over the width a cut is made with when its size is given as
/// one number: 1 for the round brilliant and the round cabochon, and for
/// the others a value inside the ranges the trade recommends:
/// - Oval 1.45: GIA 1.33-1.66 (GIA 4Cs, "Holiday Buying Guide Part 5",
///   above); Brilliant Earth 1.30-1.50 ("Ideal Diamond Proportions &
///   Diamond Ratio Guide", https://www.brilliantearth.com/guides/diamond-ratio/).
/// - Pear 1.60: GIA 1.50-1.75; Brilliant Earth 1.45-1.75.
/// - Marquise 2.00: GIA 1.75-2.25; Brilliant Earth 1.75-2.25.
/// - Cushion 1.00: Brilliant Earth 1.00-1.10 (GIA gives none).
/// - Heart 1.00: GIA "approximately 1.00:1"; Brilliant Earth 0.90-1.10.
/// - Emerald 1.40: the patent `standard_proportions` cites, "from about
///   1.35 to 1.40"; Mervis Diamond 1.30-1.50 ("Emerald Cut Diamond
///   Proportions Guide",
///   https://www.mervisdiamond.com/blogs/blog/emerald-cut-diamond-proportions-guide).
/// - Asscher 1.00: Blue Nile 1.00-1.05 ("Ideal Diamond Proportions",
///   above). Princess 1.00: StoneAlgo 1.00-1.05, "most common" 1.00.
/// - Baguette 2.00: Earthshine Jewels' baguettes of 2 × 1, 3 × 1.5 and
///   4 × 2 mm ("Baguette Diamond Size Chart",
///   https://earthshinejewels.com/collections/baguette-size-chart);
///   Mervis Diamond 1.5-5 ("Baguette Diamond Buying Guide",
///   https://www.mervisdiamond.com/blogs/blog/baguette-diamond-complete-guide-2026).
/// - Oval cabochon 4/3: 8 × 6 mm, which with 10 × 8 mm Skyjems names the
///   most produced calibrated cabochons ("Calibrated Cabochon",
///   https://skyjems.ca/pages/encyclopedia-calibrated-cabochon).
[[nodiscard]] double standard_ratio(Cut cut) noexcept;

/// The most a cut's length may be against its width: 1 for the round
/// brilliant and the round cabochon; for the fancy brilliants, as far
/// as their facets stay closed, planar and the size asked at every corner
/// of the proportion ranges (tested at these ratios; swept from 1 to 4 in
/// steps of 0.05 when they were chosen, a pear first failing at 1.85, a
/// heart at 1.65 and a marquise at 2.65), above every ratio
/// `standard_ratio` cites: pear 1.8, marquise 2.5, heart 1.6, cushion 4;
/// oval 3.5, below the one ratio, 3.9, where nearly concurrent planes put
/// faces off their planes (issue #101). The asscher and the princess 1.05,
/// the most their sources call square; the baguette 5, Mervis Diamond's
/// most; the emerald 2 and the oval cabochon 2, the project's (a longer
/// emerald is near a baguette with corners). Each step cut and cabochon is
/// tested at its maximum, the oval cabochon as a solid too.
[[nodiscard]] double maximum_ratio(Cut cut) noexcept;

/// The least and the most a stone's width may be.
struct GemWidths {
    Millimetres least;
    Millimetres most;
};

/// The widths a `cut` stone `length` long can be made in: from the width
/// `maximum_ratio` leaves it, or `GemSize::kMinimum` where that is more, to
/// its length. The length must be one a `GemSize` takes. For a cut that
/// takes one diameter both are the length.
[[nodiscard]] GemWidths gem_widths(Cut cut, Millimetres length) noexcept;

/// A gem: its cut, size, material, proportions and where it sits.
///
/// Valid by construction: `make` refuses a size the cut does not take, and
/// proportions of another family than the cut's.
class Gem final {
public:
    /// The thinnest a girdle is made, in millimetres, whatever its
    /// fraction: a 0.5 mm stone at 3 % would have a girdle of 0.015 mm. It
    /// keeps the 64 girdle facets well above `kCoincidence`.
    static constexpr double kMinimumGirdle = 0.02;

    /// A `cut` stone of `size` in `material`, placed at `frame`, with the
    /// cut's standard proportions. `Ratio` for a cut that takes one
    /// diameter (`takes_one_diameter`) given a length and a width that
    /// differ, or for any other longer than `maximum_ratio` widths. Any
    /// other cut given one diameter takes it as its length and its width
    /// from `standard_ratio` (`SizeOutOfRange` if that width is below 0.5
    /// mm). A stone's length runs along the frame's `x`.
    [[nodiscard]] static std::expected<Gem, GemError> make(Cut cut, const GemSize& size,
                                                           GemMaterial material,
                                                           const Frame& frame) noexcept;

    /// The same, with `proportions` in place of the standard ones: their
    /// fractions are of the stone's width. `ProportionsOutOfRange` if they
    /// are of another family than the cut's.
    [[nodiscard]] static std::expected<Gem, GemError> make(Cut cut, const GemSize& size,
                                                           GemMaterial material, const Frame& frame,
                                                           const Proportions& proportions) noexcept;

    [[nodiscard]] Cut cut() const noexcept { return cut_; }
    [[nodiscard]] const GemSize& size() const noexcept { return size_; }
    [[nodiscard]] GemMaterial material() const noexcept { return material_; }
    [[nodiscard]] const Frame& frame() const noexcept { return frame_; }
    [[nodiscard]] const Proportions& proportions() const noexcept { return proportions_; }

    /// The girdle's thickness: its fraction of the width, but never below
    /// `kMinimumGirdle`; 0 for a cabochon, which has none.
    [[nodiscard]] Millimetres girdle_thickness() const noexcept;

    /// Whether `lhs` and `rhs` are the same stone, value for value: exact,
    /// as a copy is to what it was copied from, and what an object's role
    /// is compared by. Not a measure of how near two computed gems are,
    /// which would need a tolerance (CODING_STANDARD.md §4).
    friend bool operator==(const Gem& lhs, const Gem& rhs) noexcept;

private:
    Gem(Cut cut, const GemSize& size, GemMaterial material, const Frame& frame,
        const Proportions& proportions) noexcept
        : cut_{cut}, size_{size}, material_{material}, frame_{frame}, proportions_{proportions} {}

    Cut cut_;
    GemSize size_;
    GemMaterial material_;
    Frame frame_;
    Proportions proportions_;
};

/// `gem` placed by `transform`: its frame moved and turned, its size
/// scaled by the transform's factor. Refused if the scaled size leaves
/// 0.5 to 30 mm (`SizeOutOfRange`), or a placed value is not finite.
[[nodiscard]] std::expected<Gem, GemError> transformed(const Gem& gem,
                                                       const Transform& transform) noexcept;

}  // namespace lilivy::core
