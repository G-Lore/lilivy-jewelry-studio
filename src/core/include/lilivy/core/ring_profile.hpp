// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>
#include <vector>

#include "lilivy/core/units.hpp"

namespace lilivy::core {

/// The cross-section of a ring's shank: what its band looks like cut
/// across, the finger running through it. Every kind is as wide as its
/// width and as thick as its thickness; the parts that are not stated
/// below are the project's choice:
/// - `HalfRound` (a D shape): a flat inside, a round outside on straight
///   sides a fifth of the thickness high.
/// - `ComfortFit`: a round inside rising a quarter of the thickness, a
///   round outside, and straight sides between, a quarter high.
/// - `Flat`: a rectangle.
/// - `FlatComfort`: a flat outside, straight sides, the comfort-fit inside.
/// - `KnifeEdge`: a flat inside, sides a third of the thickness high, and
///   two flat slopes meeting in a ridge round the middle of the outside.
/// - `Court`: the comfort-fit inside and a round outside, with sides only
///   an eighth of the thickness high between them: thin edges.
///
/// A dome rises at most half the width, so it never bulges past it: any
/// more thickness goes to the sides. Every kind has the same segments at
/// every size, so two sizes of one kind are built alike, as a tapered
/// shank needs (`geometry::make_shank`).
enum class ProfileKind : std::uint8_t {
    HalfRound,
    ComfortFit,
    Flat,
    FlatComfort,
    KnifeEdge,
    Court
};

/// Every kind, in enum order.
inline constexpr std::array kProfileKinds{ProfileKind::HalfRound, ProfileKind::ComfortFit,
                                          ProfileKind::Flat,      ProfileKind::FlatComfort,
                                          ProfileKind::KnifeEdge, ProfileKind::Court};

/// Why a profile could not be made.
enum class ProfileError : std::uint8_t {
    NotFinite,            ///< A width or thickness is NaN or infinite.
    WidthOutOfRange,      ///< The width is outside `kProfileWidths`.
    ThicknessOutOfRange,  ///< The thickness is outside `kProfileThicknesses`, or over
                          ///< twice the width.
    UnknownKind,          ///< `parse_profile_kind` knows no such name.
};

/// The widths and thicknesses a profile may have, in millimetres; a
/// thickness may also be at most twice the width.
struct ProfileLimits {
    double least;
    double most;
};
inline constexpr ProfileLimits kProfileWidths{.least = 1.0, .most = 20.0};
inline constexpr ProfileLimits kProfileThicknesses{.least = 0.5, .most = 10.0};

/// A point of a profile, in millimetres: `u` across the band, 0 at its
/// middle; `v` out from the finger, 0 at the inside.
struct OutlinePoint {
    double u;
    double v;

    friend bool operator==(const OutlinePoint& lhs, const OutlinePoint& rhs) = default;
};

/// One stretch of an outline, from where the one before it ended to `end`:
/// straight, or with `through`, the arc of a circle through that point.
struct OutlineSegment {
    OutlinePoint end;
    std::optional<OutlinePoint> through;

    friend bool operator==(const OutlineSegment& lhs, const OutlineSegment& rhs) = default;
};

/// A closed outline of lines and arcs: from `start` along each segment in
/// turn, the last ending at `start` again; counter-clockwise in (u, v).
struct ProfileOutline {
    OutlinePoint start;
    std::vector<OutlineSegment> segments;

    friend bool operator==(const ProfileOutline& lhs, const ProfileOutline& rhs) = default;
};

/// The outline of a `kind` profile `width` wide across (u from −width/2 to
/// width/2) and `thickness` thick out (v from 0 to thickness), its inside
/// edge touching v = 0.
[[nodiscard]] std::expected<ProfileOutline, ProfileError> profile_outline(ProfileKind kind,
                                                                          Millimetres width,
                                                                          Millimetres thickness);

/// The name the command line takes for `kind`: `half-round`, `comfort`,
/// `flat`, `flat-comfort`, `knife-edge`, `court`.
[[nodiscard]] std::string_view profile_key(ProfileKind kind) noexcept;

/// The kind `typed` names, in either case; `UnknownKind` for any other.
[[nodiscard]] std::expected<ProfileKind, ProfileError> parse_profile_kind(
    std::string_view typed) noexcept;

}  // namespace lilivy::core
