// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/ring_profile.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

#include "keys.hpp"

namespace lilivy::core {

namespace {

constexpr std::array<std::string_view, kProfileKinds.size()> kKeys{
    "half-round", "comfort", "flat", "flat-comfort", "knife-edge", "court"};

// Parts of the thickness. The comfort-fit inside rises a quarter of it;
// above the inside, a comfort fit's sides stand at least a quarter, a
// court's an eighth and a half round's a fifth; a knife edge's are a
// third high. Every kind has its sides at every size, so that two sizes
// of one kind are built alike, segment for segment, as a tapered shank
// needs.
constexpr double kComfortRise = 0.25;
constexpr double kComfortSides = 0.25;
constexpr double kCourtSides = 0.125;
constexpr double kHalfRoundSides = 0.2;
constexpr double kKnifeSides = 1.0 / 3.0;
// A band may be at most this many times as thick as it is wide.
constexpr double kMostThicknessPerWidth = 2.0;

/// How a kind is built: how far its inside rises at the edges, and what
/// its outside is.
enum class Outside : std::uint8_t { Flat, Dome, Ridge };

struct Recipe {
    double inside_rise;  ///< 0 for a flat inside.
    Outside outside;
    double sides_top;  ///< Where the sides end and the outside begins.
};

Recipe recipe_of(ProfileKind kind, double half_width, double thickness) noexcept {
    const double comfort = kComfortRise * thickness;
    switch (kind) {
        case ProfileKind::HalfRound:
            return {.inside_rise = 0.0,
                    .outside = Outside::Dome,
                    .sides_top = std::max(kHalfRoundSides * thickness, thickness - half_width)};
        case ProfileKind::ComfortFit:
            return {.inside_rise = comfort,
                    .outside = Outside::Dome,
                    .sides_top =
                        std::max(comfort + (kComfortSides * thickness), thickness - half_width)};
        case ProfileKind::Flat:
            return {.inside_rise = 0.0, .outside = Outside::Flat, .sides_top = thickness};
        case ProfileKind::FlatComfort:
            return {.inside_rise = comfort, .outside = Outside::Flat, .sides_top = thickness};
        case ProfileKind::KnifeEdge:
            return {.inside_rise = 0.0,
                    .outside = Outside::Ridge,
                    .sides_top = kKnifeSides * thickness};
        case ProfileKind::Court:
            return {
                .inside_rise = comfort,
                .outside = Outside::Dome,
                .sides_top = std::max(comfort + (kCourtSides * thickness), thickness - half_width)};
    }
    std::abort();  // An enum value past the list: no factory makes one.
}

/// Whether `value` lies in `limits`.
bool within(double value, const ProfileLimits& limits) noexcept {
    return value >= limits.least && value <= limits.most;
}

}  // namespace

std::expected<ProfileOutline, ProfileError> profile_outline(ProfileKind kind, Millimetres width,
                                                            Millimetres thickness) {
    const double across = width.value();
    const double out = thickness.value();
    if (!std::isfinite(across) || !std::isfinite(out)) {
        return std::unexpected{ProfileError::NotFinite};
    }
    if (!within(across, kProfileWidths)) {
        return std::unexpected{ProfileError::WidthOutOfRange};
    }
    if (!within(out, kProfileThicknesses) || out > kMostThicknessPerWidth * across) {
        return std::unexpected{ProfileError::ThicknessOutOfRange};
    }

    const double half = across / 2.0;
    const Recipe recipe = recipe_of(kind, half, out);
    const double sides_top = recipe.sides_top;
    const double rise = recipe.inside_rise;

    const OutlinePoint start{.u = -half, .v = rise};
    std::vector<OutlineSegment> segments;
    // The inside, left to right.
    if (rise > 0.0) {
        segments.push_back(
            {.end = {.u = half, .v = rise}, .through = OutlinePoint{.u = 0.0, .v = 0.0}});
    } else {
        segments.push_back({.end = {.u = half, .v = 0.0}, .through = std::nullopt});
    }
    // The right side, up to the outside.
    segments.push_back({.end = {.u = half, .v = sides_top}, .through = std::nullopt});
    // The outside, right to left.
    switch (recipe.outside) {
        case Outside::Flat:
            segments.push_back({.end = {.u = -half, .v = out}, .through = std::nullopt});
            break;
        case Outside::Dome:
            segments.push_back(
                {.end = {.u = -half, .v = sides_top}, .through = OutlinePoint{.u = 0.0, .v = out}});
            break;
        case Outside::Ridge:
            segments.push_back({.end = {.u = 0.0, .v = out}, .through = std::nullopt});
            segments.push_back({.end = {.u = -half, .v = sides_top}, .through = std::nullopt});
            break;
    }
    // The left side, down to the start.
    segments.push_back({.end = start, .through = std::nullopt});
    return ProfileOutline{.start = start, .segments = std::move(segments)};
}

std::string_view profile_key(ProfileKind kind) noexcept {
    const auto index = static_cast<std::size_t>(kind);
    if (index >= kKeys.size()) {
        std::abort();  // An enum value past the list: no factory makes one.
    }
    return kKeys.at(index);
}

std::expected<ProfileKind, ProfileError> parse_profile_kind(std::string_view typed) noexcept {
    // An index rather than the iterator itself, as `parse_alloy` explains.
    const auto index = static_cast<std::size_t>(std::ranges::distance(
        kKeys.begin(), std::ranges::find_if(kKeys, [typed](std::string_view key) {
            return detail::same_letters(typed, key);
        })));
    if (index >= kProfileKinds.size()) {
        return std::unexpected{ProfileError::UnknownKind};
    }
    return kProfileKinds.at(index);
}

}  // namespace lilivy::core
