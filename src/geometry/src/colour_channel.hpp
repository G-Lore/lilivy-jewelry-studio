// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: a colour channel a file gives as a real
// number, made the byte a `core::Rgb` holds.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace lilivy::geometry::detail {

/// `value`, a channel from 0 to 1, as one from 0 to 255: clamped to the
/// range and rounded. A NaN, which `std::clamp` passes through and whose
/// rounding `std::lround` leaves unspecified, is 0 (#44).
[[nodiscard]] inline std::uint8_t colour_channel(double value) noexcept {
    constexpr double kChannelMax = 255.0;
    if (std::isnan(value)) {
        return 0;
    }
    return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0, 1.0) * kChannelMax));
}

}  // namespace lilivy::geometry::detail
