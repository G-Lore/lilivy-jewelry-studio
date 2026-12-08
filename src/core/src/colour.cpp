// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/colour.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace lilivy::core {
namespace {

// WCAG 2's relative luminance: each sRGB channel linearised, then weighted
// by how bright the eye sees it (ITU-R BT.709 primaries).
constexpr double kChannelMax = 255.0;
constexpr double kLinearBelow = 0.03928;
constexpr double kLinearSlope = 12.92;
constexpr double kGammaOffset = 0.055;
constexpr double kGammaScale = 1.055;
constexpr double kGamma = 2.4;
constexpr double kRedWeight = 0.2126;
constexpr double kGreenWeight = 0.7152;
constexpr double kBlueWeight = 0.0722;
/// What WCAG adds to both luminances, for the flare of a real screen.
constexpr double kFlare = 0.05;

double linear(std::uint8_t channel) noexcept {
    const double value = static_cast<double>(channel) / kChannelMax;
    return value <= kLinearBelow ? value / kLinearSlope
                                 : std::pow((value + kGammaOffset) / kGammaScale, kGamma);
}

double luminance(Rgb colour) noexcept {
    return (kRedWeight * linear(colour.red)) + (kGreenWeight * linear(colour.green)) +
           (kBlueWeight * linear(colour.blue));
}

}  // namespace

double contrast_ratio(Rgb a, Rgb b) noexcept {
    const double first = luminance(a);
    const double second = luminance(b);
    return (std::max(first, second) + kFlare) / (std::min(first, second) + kFlare);
}

}  // namespace lilivy::core
