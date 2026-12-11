// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <expected>
#include <string_view>

namespace lilivy::core {

/// A mass in grams.
///
/// Strong type, as `Millimetres` is: a weight never goes where a length or
/// a volume is expected. Ordering only, for the same reason as a length's.
class Grams final {
public:
    constexpr explicit Grams(double value) noexcept : value_{value} {}

    [[nodiscard]] constexpr double value() const noexcept { return value_; }

    friend constexpr auto operator<=>(const Grams& lhs, const Grams& rhs) noexcept = default;
    friend constexpr bool operator==(const Grams& lhs, const Grams& rhs) = delete;

private:
    double value_;
};

/// A casting alloy a metal part of a jewel is made of.
enum class Alloy : std::uint8_t {
    Gold24k,
    Gold22kYellow,
    Gold18kYellow,
    Gold18kWhite,
    Gold18kRose,
    Gold14kYellow,
    Gold14kWhite,
    Gold14kRose,
    Gold10kYellow,
    Sterling925,
    Platinum950,
    Palladium950,
};

/// What the table says of one alloy.
struct AlloyFacts {
    Alloy alloy;
    /// Its name in a command and in a document file: `18k-yellow`.
    std::string_view key;
    /// Parts per thousand of the precious metal: gold, silver, platinum or
    /// palladium.
    unsigned fineness;
    /// Grams per cubic centimetre, as cast.
    double density;
};

/// Every alloy, in enum order. A density is one recipe's: alloys of one
/// name differ by a few per cent from one refiner to the next, so a casting
/// weight is an estimate, as a caster's own is. Sources, row by row:
/// - 24k: fine gold, 19.32 g/cm³ (APMEX, "How to Use the Specific Gravity
///   of Gold to Test Purity",
///   https://learn.apmex.com/learning-guide/bullion/specific-gravity-of-gold/;
///   Stuller's article below gives 19.36).
/// - 22k yellow: Palloys, "Specific Gravities" technical guide, code 22YG
///   (https://www.palloys.com/resources/technicalGuides/specificGravities);
///   Ore-Metals' 22ct yellow casting grain states the same 17.80 g/cc.
/// - 18k, 14k and 10k: Stuller, "Where can I find the specific gravity of
///   various materials?", 2012-08-15
///   (https://www.stuller.com/articles/view/where-to-find-gravity-of-materials/):
///   18K Yellow 15.58, White 14.64 (a nickel white; a palladium white is
///   denser), Red 15.18; 14K Yellow 13.07, White 12.61, Red 13.26;
///   10K Yellow 11.57. Stuller's "Red" is the rose gold here.
/// - Sterling 925: the same Stuller article, Sterling 10.40.
/// - Platinum 950: the same Stuller article, Platinum Cobalt 20.80, the
///   common 950 casting alloy (a ruthenium or iridium 950 is 20.7 to 21.4).
/// - Palladium 950: Hoover & Strong, "TruPd 950 Palladium" data sheet
///   (http://technical-articles.hooverandstrong.com/wordpress/trupdtm-950-palladium-the-new-white-metal/),
///   11.84 g/cm³.
inline constexpr std::array kAlloys{
    AlloyFacts{.alloy = Alloy::Gold24k, .key = "24k", .fineness = 999, .density = 19.32},
    AlloyFacts{
        .alloy = Alloy::Gold22kYellow, .key = "22k-yellow", .fineness = 916, .density = 17.80},
    AlloyFacts{
        .alloy = Alloy::Gold18kYellow, .key = "18k-yellow", .fineness = 750, .density = 15.58},
    AlloyFacts{.alloy = Alloy::Gold18kWhite, .key = "18k-white", .fineness = 750, .density = 14.64},
    AlloyFacts{.alloy = Alloy::Gold18kRose, .key = "18k-rose", .fineness = 750, .density = 15.18},
    AlloyFacts{
        .alloy = Alloy::Gold14kYellow, .key = "14k-yellow", .fineness = 585, .density = 13.07},
    AlloyFacts{.alloy = Alloy::Gold14kWhite, .key = "14k-white", .fineness = 585, .density = 12.61},
    AlloyFacts{.alloy = Alloy::Gold14kRose, .key = "14k-rose", .fineness = 585, .density = 13.26},
    AlloyFacts{
        .alloy = Alloy::Gold10kYellow, .key = "10k-yellow", .fineness = 417, .density = 11.57},
    AlloyFacts{
        .alloy = Alloy::Sterling925, .key = "sterling-925", .fineness = 925, .density = 10.40},
    AlloyFacts{
        .alloy = Alloy::Platinum950, .key = "platinum-950", .fineness = 950, .density = 20.80},
    AlloyFacts{
        .alloy = Alloy::Palladium950, .key = "palladium-950", .fineness = 950, .density = 11.84},
};

/// What the table says of `alloy`.
[[nodiscard]] const AlloyFacts& facts(Alloy alloy) noexcept;

/// Why a name is no alloy.
enum class AlloyError : std::uint8_t {
    Unknown,  ///< No alloy has the name.
};

/// The alloy whose key is `name` (`18k-yellow`), letters in either case.
[[nodiscard]] std::expected<Alloy, AlloyError> parse_alloy(std::string_view name) noexcept;

/// What a part of `volume_mm3` cubic millimetres weighs, cast in `alloy`:
/// the volume times the alloy's density. The volume is the model's, not
/// the wax's: no shrinkage, sprue or loss is added.
[[nodiscard]] Grams casting_weight(double volume_mm3, Alloy alloy) noexcept;

}  // namespace lilivy::core
