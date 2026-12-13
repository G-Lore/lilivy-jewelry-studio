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
    ProportionsOutOfRange,  ///< A proportion is outside what the facet layout holds.
    NotYetSupported,        ///< The cut is declared but cannot be built yet.
    Malformed,              ///< The text is not a size: `6.5` or `7x5`.
};

/// Every cut of the gem library. The round brilliant and the five fancy
/// brilliants (oval to heart) can be made; the step cuts and the cabochons
/// come next, part of ROADMAP M3.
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
/// no cut has it. Every cut is found, those not built yet included:
/// `Gem::make` is what refuses them.
[[nodiscard]] std::optional<Cut> parse_cut(std::string_view key) noexcept;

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

/// The numbers a cut's proportions are given by. Every fraction is of the
/// girdle's diameter, except the star length, which is of the distance
/// from the table's edge to the girdle, and the lower-half length, which is
/// of the distance from the girdle to the axis (to the culet, as GIA
/// reports it, when the culet is pointed).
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

/// A brilliant cut's proportions, within the ranges the facet layout is
/// known to hold (each range's every corner is tested).
///
/// Valid by construction: `make` refuses values outside the ranges.
class Proportions final {
public:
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

    /// `values`, if each is within its range (bounds included; the culet
    /// from 0, a pointed culet).
    [[nodiscard]] static std::expected<Proportions, GemError> make(
        const ProportionValues& values) noexcept;

    [[nodiscard]] const ProportionValues& values() const noexcept { return values_; }

private:
    explicit constexpr Proportions(const ProportionValues& values) noexcept : values_{values} {}

    friend std::optional<Proportions> standard_proportions(Cut cut) noexcept;

    ProportionValues values_;
};

/// The proportions a cut is made with unless others are given, or none
/// for a cut whose proportions are not defined yet (the step cuts and the
/// cabochons). The five fancy brilliants (oval, pear, marquise, cushion,
/// heart) take the round brilliant's, as fractions of their width: GIA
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
[[nodiscard]] std::optional<Proportions> standard_proportions(Cut cut) noexcept;

/// The length over the width a cut is made with when its size is given as
/// one number, or none for a cut not built yet: 1 for the round brilliant,
/// and for the fancy brilliants a value inside the ranges the trade
/// recommends:
/// - Oval 1.45: GIA 1.33-1.66 (GIA 4Cs, "Holiday Buying Guide Part 5",
///   above); Brilliant Earth 1.30-1.50 ("Ideal Diamond Proportions &
///   Diamond Ratio Guide", https://www.brilliantearth.com/guides/diamond-ratio/).
/// - Pear 1.60: GIA 1.50-1.75; Brilliant Earth 1.45-1.75.
/// - Marquise 2.00: GIA 1.75-2.25; Brilliant Earth 1.75-2.25.
/// - Cushion 1.00: Brilliant Earth 1.00-1.10 (GIA gives none).
/// - Heart 1.00: GIA "approximately 1.00:1"; Brilliant Earth 0.90-1.10.
[[nodiscard]] std::optional<double> standard_ratio(Cut cut) noexcept;

/// The most a cut's length may be against its width, or none for a cut not
/// built yet: 1 for the round brilliant; for the fancy brilliants, as far
/// as their facets stay closed, planar and the size asked at every corner
/// of the proportion ranges (tested at these ratios; swept from 1 to 4 in
/// steps of 0.05 when they were chosen, a pear first failing at 1.85, a
/// heart at 1.65 and a marquise at 2.65), above every ratio
/// `standard_ratio` cites: pear 1.8, marquise 2.5, heart 1.6, cushion 4;
/// oval 3.5, below the one ratio, 3.9, where nearly concurrent planes put
/// faces off their planes (issue #101).
[[nodiscard]] std::optional<double> maximum_ratio(Cut cut) noexcept;

/// A gem: its cut, size, material, proportions and where it sits.
///
/// Valid by construction: `make` refuses a cut that cannot be built yet
/// and a size the cut does not take.
class Gem final {
public:
    /// The thinnest a girdle is made, in millimetres, whatever its
    /// fraction: a 0.5 mm stone at 3 % would have a girdle of 0.015 mm. It
    /// keeps the 64 girdle facets well above `kCoincidence`.
    static constexpr double kMinimumGirdle = 0.02;

    /// A `cut` stone of `size` in `material`, placed at `frame`, with the
    /// cut's standard proportions. `NotYetSupported` for a cut with none;
    /// `Ratio` for a round brilliant given a length and a width that
    /// differ, or for a fancy brilliant longer than `maximum_ratio` widths.
    /// A fancy brilliant given one diameter takes it as its length and its
    /// width from `standard_ratio` (`SizeOutOfRange` if that width is below
    /// 0.5 mm). A fancy stone's length runs along the frame's `x`.
    [[nodiscard]] static std::expected<Gem, GemError> make(Cut cut, const GemSize& size,
                                                           GemMaterial material,
                                                           const Frame& frame) noexcept;

    /// The same, with `proportions` in place of the standard ones: their
    /// fractions are of the stone's width.
    [[nodiscard]] static std::expected<Gem, GemError> make(Cut cut, const GemSize& size,
                                                           GemMaterial material, const Frame& frame,
                                                           const Proportions& proportions) noexcept;

    [[nodiscard]] Cut cut() const noexcept { return cut_; }
    [[nodiscard]] const GemSize& size() const noexcept { return size_; }
    [[nodiscard]] GemMaterial material() const noexcept { return material_; }
    [[nodiscard]] const Frame& frame() const noexcept { return frame_; }
    [[nodiscard]] const Proportions& proportions() const noexcept { return proportions_; }

    /// The girdle's thickness: its fraction of the width, but never below
    /// `kMinimumGirdle`.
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
