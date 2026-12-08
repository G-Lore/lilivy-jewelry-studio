// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace lilivy::core {

/// A display colour, 8 bits per channel, in sRGB: a layer's colour, which its
/// objects are drawn in, or one of the interface's tones. Kernel- and
/// UI-free; the ui layer converts it to a `QColor` at its boundary.
struct Rgb {
    std::uint8_t red;
    std::uint8_t green;
    std::uint8_t blue;

    friend constexpr bool operator==(const Rgb& lhs, const Rgb& rhs) noexcept = default;
};

/// The contrast ratio of two colours as WCAG 2 defines it, from 1 (the
/// same luminance) to 21 (black on white), whichever order they come in:
/// (L1 + 0.05) / (L2 + 0.05), L1 the lighter colour's relative luminance.
/// WCAG asks 4.5 of body text, 3 of large text and of a control's outline.
[[nodiscard]] double contrast_ratio(Rgb a, Rgb b) noexcept;

}  // namespace lilivy::core
