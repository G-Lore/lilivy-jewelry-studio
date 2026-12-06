// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace lilivy::core {

/// A display colour, 8 bits per channel, in sRGB: a layer's colour, which its
/// objects are drawn in. Kernel- and UI-free; the ui layer converts it to a
/// `QColor` at its boundary.
struct Rgb {
    std::uint8_t red;
    std::uint8_t green;
    std::uint8_t blue;

    friend constexpr bool operator==(const Rgb& lhs, const Rgb& rhs) noexcept = default;
};

}  // namespace lilivy::core
