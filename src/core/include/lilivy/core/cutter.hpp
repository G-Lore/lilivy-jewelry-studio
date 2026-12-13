// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

/// Why a cutter's spec could not be made.
enum class CutterError : std::uint8_t {
    NotFinite,   ///< A value given is infinite or NaN.
    OutOfRange,  ///< A value is outside the range `CutterSpec` gives for it.
};

/// The numbers a cutter is made from. Every length is in millimetres, as a
/// jeweller gives a clearance whatever the stone's size; the hole alone is a
/// share of the stone.
struct CutterValues {
    /// The gap all round the girdle, square to it, between the stone and
    /// the seat's wall.
    Millimetres girdle_clearance;
    /// How far above the girdle's top the seat's wall rises at least.
    Millimetres seat_height;
    /// How far the cutter reaches above the stone's top, or above the seat's
    /// wall where that is higher.
    Millimetres top_extension;
    /// The gap between the pavilion and the cutter's sloping wall below it,
    /// square to the wall, carried on down past the hole, where they come
    /// nearest: exactly that for the round brilliant, at least that for the
    /// other cuts, whose deepest points can set the wall lower (except by a
    /// heart's cleft, where it can fall a few hundredths short of a large
    /// clearance, #110); under a cabochon, the gap below its flat base.
    Millimetres pavilion_clearance;
    /// The hole under the stone: its width, a share of the stone's width,
    /// and its length about the same share of the stone's length (see
    /// `cutter_sections`).
    double hole_diameter;
    /// How far the hole reaches below the stone's lowest point (below a
    /// cabochon's floor, `pavilion_clearance` under its base), or below
    /// where the sloping wall narrows into it where that is lower.
    Millimetres hole_depth;
};

/// A cutter's numbers, each within its range.
///
/// Valid by construction: `make` refuses values outside the ranges.
class CutterSpec final {
public:
    /// The girdle clearance from 0.01 mm, so that a stone's girdle is never
    /// on the seat's wall, to 1 mm.
    static constexpr double kGirdleClearanceMinimum = 0.01;
    static constexpr double kGirdleClearanceMaximum = 1.0;
    static constexpr double kSeatHeightMaximum = 10.0;
    /// The top extension from 0.1 mm, so that the cutter's top is never the
    /// stone's table, to 30 mm, the largest stone's size.
    static constexpr double kTopExtensionMinimum = 0.1;
    static constexpr double kTopExtensionMaximum = 30.0;
    static constexpr double kPavilionClearanceMaximum = 1.0;
    /// A seat always has a hole, for light and for cleaning: from 10 % of
    /// the stone's width to 90 %.
    static constexpr double kHoleDiameterMinimum = 0.1;
    static constexpr double kHoleDiameterMaximum = 0.9;
    static constexpr double kHoleDepthMinimum = 0.1;
    static constexpr double kHoleDepthMaximum = 30.0;

    /// `values`, if each is finite and within its range (bounds included;
    /// the seat height and the pavilion clearance from 0).
    [[nodiscard]] static std::expected<CutterSpec, CutterError> make(
        const CutterValues& values) noexcept;

    /// The cutter made unless other numbers are given, the project's
    /// choices: a girdle clearance and a pavilion clearance of 0.05 mm, a
    /// seat 0.3 mm above the girdle, a top 2 mm above the stone, and a hole
    /// half the stone's width across, 1 mm below it.
    [[nodiscard]] static CutterSpec standard() noexcept;

    [[nodiscard]] const CutterValues& values() const noexcept { return values_; }

private:
    explicit constexpr CutterSpec(const CutterValues& values) noexcept : values_{values} {}

    CutterValues values_;
};

/// A point of a cutter's profile: how far from the stone's axis, and how
/// high above its girdle plane, in millimetres, in the stone's own frame.
struct ProfilePoint {
    double radius;
    double z;
};

/// The half section of a cutter that turns about its stone's axis (z):
/// points from the axis at the top, out and down the outside, back to the
/// axis at the bottom. Straight lines join them, and the axis closes it.
struct CutterProfile {
    std::vector<ProfilePoint> points;
};

/// One section of a cutter that is not turned: an outline in the plane `z`
/// of the stone's own frame.
struct CutterSection {
    double z = 0.0;
    Outline outline;
};

/// The profile of `gem`'s cutter made to `spec`, for the stones a cutter
/// turns about their axis: the round brilliant and both cabochons, the oval
/// cabochon's across its width, to be stretched along x to its length
/// (which stretches the clearances along x with it); none for any other.
///
/// From the top down: the top, `top_extension` above the higher of the
/// stone's top and `seat_height` above its girdle; a straight wall outside
/// the girdle by `girdle_clearance` (the girdle's own corners for a round
/// brilliant, whose girdle facets lie outside its circle) down to the
/// girdle's bottom; then a wall sloping in at the pavilion's angle (its
/// mains'), moved down just far enough for every edge of the pavilion to
/// be inside it by `pavilion_clearance` (square to the wall), a straight
/// wall below the girdle making up the difference. The slope holds the
/// pavilion as if it ran on down past the hole, so that the hole, narrower,
/// holds the stone under it too; then the hole,
/// `hole_diameter` of the width across, from where the sloping wall narrows
/// to it down to `hole_depth` below the stone's lowest point or below that,
/// whichever is lower. A cabochon has no sloping wall: its cutter's floor
/// is `pavilion_clearance` below its flat base, and the hole is under it.
/// The stone is inside its cutter, whatever the spec.
[[nodiscard]] std::optional<CutterProfile> cutter_profile(const Gem& gem, const CutterSpec& spec);

/// The sections of `gem`'s cutter made to `spec`, for the stones whose
/// cutter is not turned: every cut but the round brilliant and the
/// cabochons; none for those. Top first, each a polygon with as many points
/// as the others, point for point: straight lines from each point to the
/// same point of the next section make the cutter's walls.
///
/// The same parts as `cutter_profile`, about the girdle's outline
/// (`girdle_outline`) moved out by `girdle_clearance` (each side moved
/// square to itself): that outline at the top and at the girdle's bottom
/// (and lower, where the sloping wall must start lower to hold the
/// pavilion); then, where the wall has narrowed into the hole, the same
/// outline scaled about its centre so that its width is `hole_diameter` of
/// the stone's; and that again at the hole's bottom. Between two sections a
/// section of the wall is the outline scaled by a share in between, so
/// every wall is flat and the sloping part is a cone over the outline: its
/// slope is the pavilion's angle across the stone's width (shallower along
/// its length), and points along each pavilion edge are checked to be
/// inside it. The stone is inside its cutter, whatever the spec.
[[nodiscard]] std::optional<std::vector<CutterSection>> cutter_sections(const Gem& gem,
                                                                        const CutterSpec& spec);

}  // namespace lilivy::core
