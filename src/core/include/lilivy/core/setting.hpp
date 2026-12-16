// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <expected>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

// A setting is a body made from a gem when a command runs, with no role
// and no link back to the gem (ADR025): these are the numbers it is made
// from and where its parts go, in the gem's frame. The defaults and the
// trade sources behind them are in docs/settings.md.

/// Why a setting's numbers could not be taken.
enum class SettingError : std::uint8_t {
    NotFinite,   ///< A value given is infinite or NaN.
    OutOfRange,  ///< A value is outside the range its spec gives for it.
    GapTooWide,  ///< Neighbouring halo stones are further apart than a shared prong spans.
};

/// How a prong ends above the stone: a round bead, or cut flat.
enum class ProngTip : std::uint8_t { Round, Flat };

/// The numbers a head's prongs are made from, in millimetres. Prongs are
/// made straight, as a head is cast: the setter cuts each one's bearing
/// and bends its tip over the crown at the bench.
struct ProngValues {
    /// How many prongs.
    std::uint32_t count;
    /// The prong wire's diameter.
    Millimetres wire;
    /// How far each prong's tip rises above the stone's top.
    Millimetres height;
    /// How far each prong reaches below the bottom of the girdle.
    Millimetres sink;
    /// How each prong ends.
    ProngTip tip;
};

/// A head's prong numbers, each within its range.
///
/// Valid by construction: `make` refuses values outside the ranges.
class ProngSpec final {
public:
    /// Three prongs at least, the fewest that hold a stone; twelve at most.
    static constexpr std::uint32_t kCountMinimum = 3;
    static constexpr std::uint32_t kCountMaximum = 12;
    /// A wire from 0.5 mm, the thinnest the trade sets melee with
    /// (docs/settings.md), to 2 mm.
    static constexpr double kWireMinimum = 0.5;
    static constexpr double kWireMaximum = 2.0;
    static constexpr double kHeightMaximum = 3.0;
    static constexpr double kSinkMinimum = 0.1;
    static constexpr double kSinkMaximum = 30.0;

    /// `values`, if each is finite and within its range (bounds included;
    /// the height from 0).
    [[nodiscard]] static std::expected<ProngSpec, SettingError> make(
        const ProngValues& values) noexcept;

    /// The prongs `gem` takes unless others are given (docs/settings.md):
    /// a round or oval stone, brilliant or cabochon, 4 under 6 mm wide and 6
    /// from 6 mm; a pear, a marquise or a heart 6; a cushion and the step
    /// cuts 4, one on each corner. The wire 0.6 mm up to 3 mm wide, 1.0 mm
    /// from 6.5 mm, and in proportion between; the tip a wire's diameter
    /// above the stone's top, round; the prongs down to the stone's lowest
    /// point, or a wire's diameter below the girdle where that is lower.
    /// Not `noexcept`: it reads the stone's facets, which allocates.
    [[nodiscard]] static ProngSpec standard(const Gem& gem);

    /// The standard prongs of `gem` with `wire` in place of the standard
    /// wire, the tip and the sink following it as `standard` says; refused
    /// as `make` refuses a wire.
    [[nodiscard]] static std::expected<ProngSpec, SettingError> standard(const Gem& gem,
                                                                         Millimetres wire);

    [[nodiscard]] const ProngValues& values() const noexcept { return values_; }

private:
    explicit constexpr ProngSpec(const ProngValues& values) noexcept : values_{values} {}

    ProngValues values_;
};

/// The fewest prongs `gem`'s cut is set with: one on each of its points
/// and corners (`prong_placements`), and never fewer than
/// `ProngSpec::kCountMinimum`: 4 for a cushion and the step cuts, 3 for
/// any other.
[[nodiscard]] std::uint32_t least_prongs(Cut cut) noexcept;

/// Where one prong goes, in model space: its axis runs from `foot`, below
/// the girdle, through `seat`, where it touches the girdle's outline, to
/// `tip`, above the stone; `axis` is the unit direction from foot to tip,
/// the gem's frame z.
struct ProngPlacement {
    Point3 foot;
    Point3 seat;
    Point3 tip;
    Vector3 axis;
};

/// The prongs of `gem`'s head made to `spec`, `spec`'s count of them, but
/// never fewer than `least_prongs`.
///
/// Round stones (the round brilliant and cabochon) take them evenly about
/// the frame's z, turned half a step from x, so that none is on the
/// stone's length. Every other cut by arc length along its girdle's
/// outline (`girdle_outline`): a pear's and a heart's point, a marquise's
/// two points, and the corners of a cushion and of the step cuts (the
/// middle of an emerald's or an asscher's cut corner) take a prong each;
/// the rest go evenly between them, each stretch between two given as many
/// as its share of the outline's length (the largest remainders first); an
/// oval, with none, takes them half a step from +x, as a round does.
///
/// Each seat lies in the girdle's plane, outside the outline square to it
/// (along the bisector at a corner) by just enough to be the wire's radius
/// from the outline: a prong touches the girdle and does not cut into it,
/// in a heart's cleft too. A cabochon's outline only passes through points
/// of its curved base, so its seats stand out by a chord's greatest
/// sagitta more, clear of the curve between them. The axis is the frame's z: the foot `sink` below
/// the girdle's bottom, the tip `height` above the stone's top.
[[nodiscard]] std::vector<ProngPlacement> prong_placements(const Gem& gem, const ProngSpec& spec);

/// The numbers of a head's gallery rail, in millimetres: how far its
/// centre lies below the girdle's bottom, and its wire's diameter.
struct GalleryValues {
    Millimetres height;
    Millimetres wire;
};

/// The gallery that suits `spec` (docs/settings.md): its centre half way
/// down the prongs below the girdle, its wire 0.7 of the prongs', but never
/// below `kGalleryWireMinimum`.
[[nodiscard]] GalleryValues standard_gallery(const ProngSpec& spec) noexcept;

/// The thinnest gallery wire, in millimetres.
inline constexpr double kGalleryWireMinimum = 0.3;

/// `gallery` if it fits `spec`'s prongs: finite, its centre from the
/// girdle's bottom (0) down to the prongs' feet (`sink`), its wire from
/// `kGalleryWireMinimum` to the prongs' own. A thicker rail would stand
/// inside the prongs' line toward the stone.
[[nodiscard]] std::expected<GalleryValues, SettingError> check_gallery(
    const ProngSpec& spec, const GalleryValues& gallery) noexcept;

/// The line the gallery rail's centre follows, in `gem`'s girdle plane and
/// own frame (as `girdle_outline`; the rail lies `GalleryValues::height`
/// below the girdle's bottom, which does not change the line): the
/// girdle's outline moved out by the prong wire's radius (and a cabochon's
/// by its chords' sagitta more), so that it runs through every prong's
/// axis, each corner rounded to that radius (where the outline turns back,
/// in a heart's cleft, as far as the sides beside it allow), a rounded
/// corner's points no further apart than 15° of its turn.
/// Counter-clockwise, as the outline.
[[nodiscard]] Outline gallery_outline(const Gem& gem, const ProngSpec& spec);

/// The numbers a halo is made from, in millimetres: a ring of round
/// brilliants about a centre stone, their girdles `centre_gap` from the
/// centre's and `stone_gap` from each other's.
struct HaloValues {
    /// The halo stones' diameter.
    Millimetres stone;
    /// Between the centre's girdle and each halo stone's, in its plane.
    Millimetres centre_gap;
    /// Between neighbouring halo stones' girdles.
    Millimetres stone_gap;
    /// How far below the centre's girdle plane the halo stones' girdles lie.
    Millimetres depth;
};

/// A halo's numbers, each within its range.
///
/// Valid by construction: `make` refuses values outside the ranges.
class HaloSpec final {
public:
    /// Halo stones from the smallest gem the library makes, 0.5 mm, to
    /// 5 mm (the project's choice; docs/settings.md).
    static constexpr double kStoneMinimum = 0.5;
    static constexpr double kStoneMaximum = 5.0;
    /// Either gap from 0 (girdles touching) to 2 mm.
    static constexpr double kGapMaximum = 2.0;
    /// The halo's girdles from the centre's plane (0) to 5 mm below it.
    static constexpr double kDepthMaximum = 5.0;
    /// The gap a halo takes unless another is given: 0.15 mm, the middle
    /// of the owner's 0.1 to 0.2 mm (docs/settings.md).
    static constexpr double kStandardGap = 0.15;

    /// `values`, if each is finite and within its range (bounds included).
    [[nodiscard]] static std::expected<HaloSpec, SettingError> make(
        const HaloValues& values) noexcept;

    /// A halo of `stone` stones with the standard gap to the centre and
    /// between them, at the centre's girdle plane; refused as `make`
    /// refuses the stone.
    [[nodiscard]] static std::expected<HaloSpec, SettingError> standard(Millimetres stone) noexcept;

    [[nodiscard]] const HaloValues& values() const noexcept { return values_; }

private:
    explicit constexpr HaloSpec(const HaloValues& values) noexcept : values_{values} {}

    HaloValues values_;
};

/// The line the halo stones' centres lie on, in the centre stone's girdle
/// plane and own frame (as `girdle_outline`): every point of it as far
/// from the centre's girdle outline as a halo stone's girdle reaches from
/// its centre (its outline's furthest point) and the centre gap together,
/// a cabochon's by its chords' sagitta more (as its prongs stand out).
/// Round a convex corner it is an arc about the corner, drawn as chords
/// no shorter than that distance; where the outline turns in (a heart's
/// cleft) the two sides' lines meet, and what of them would come nearer
/// is left out, so that the line never crosses itself. It starts where it
/// crosses the frame's +x axis and runs counter-clockwise.
[[nodiscard]] Outline halo_line(const Gem& centre, const HaloSpec& halo);

/// Where a halo's parts go, in model space.
struct HaloLayout {
    /// The halo stones, round brilliants of the centre's material, each
    /// table parallel to the centre's and its x along the halo line.
    std::vector<Gem> stones;
    /// One prong between each two neighbouring stones, on the line's
    /// outer side, all but touching both girdles; from below the stones to above
    /// them.
    std::vector<ProngPlacement> prongs;
    /// The rail under the stones, through every prong's axis: points in
    /// the plane of `rail_frame`'s x and y.
    Outline rail;
    /// The plane the rail's centre lies in: the centre's frame lowered.
    Frame rail_frame;
    /// The rail wire's diameter.
    Millimetres rail_wire;
};

/// The halo of `halo`'s stones about `centre`, held by prongs of `prongs`'
/// wire, height and tip. The stones are spaced round `halo_line` as
/// `space_along` spaces a loop, by their girdles' widest reach, so that
/// neighbouring girdles keep `stone_gap` at least, every gap evened out;
/// each stone's girdle is `depth` below the centre's girdle plane. Each
/// prong's seat is between two neighbours, out from the middle of the
/// chord joining their centres (away from the centre stone) until its
/// wire stands 5 µm off both girdles: no exact touch, which the kernel's
/// booleans misread. The rail's wire is the gallery wire
/// the prongs take (`standard_gallery`); it runs wholly below the stones'
/// lowest point, and the prongs' feet a rail's radius below its bottom, so
/// that none ends flush with it: they reach `prongs`' sink below the
/// halo's girdles, or that much further where the sink leaves no room. A
/// ring of fewer than 3 stones is none: empty stones, prongs and rail.
/// `GapTooWide` if neighbours, their gaps evened out, are so far apart
/// that no prong between them reaches both: a shared prong holds stones
/// only as far apart as its wire is thick. `NotFinite` if a place is not
/// finite.
[[nodiscard]] std::expected<HaloLayout, SettingError> halo_stations(const Gem& centre,
                                                                    const HaloSpec& halo,
                                                                    const ProngSpec& prongs);

}  // namespace lilivy::core
