// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/ring_size.hpp"

#include <cmath>
#include <numbers>

namespace lilivy::core {

namespace {

// US ring size scale: inner diameter (mm) = kDiameterAtZero + kMmPerSize * size.
// Size 0 = 11.63 mm, each whole size adds 0.8128 mm (0.032 in).
constexpr double kDiameterAtZero = 11.63;
constexpr double kMmPerSize = 0.8128;
constexpr double kLimitTolerance = 1e-9;

}  // namespace

std::expected<UsRingSize, RingSizeError> UsRingSize::from_number(double size) noexcept {
    if (!std::isfinite(size)) {
        return std::unexpected{RingSizeError::NotFinite};
    }
    if (size < kMinSize || size > kMaxSize) {
        return std::unexpected{RingSizeError::OutOfRange};
    }
    return UsRingSize{size};
}

std::expected<UsRingSize, RingSizeError> UsRingSize::from_inner_diameter(
    Millimetres diameter) noexcept {
    if (!std::isfinite(diameter.value())) {
        return std::unexpected{RingSizeError::NotFinite};
    }
    double size = (diameter.value() - kDiameterAtZero) / kMmPerSize;
    // Absorb floating-point rounding so that exact limit diameters
    // (e.g. the diameter of size 16) map back to a valid size.
    if (std::abs(size - kMinSize) < kLimitTolerance) {
        size = kMinSize;
    } else if (std::abs(size - kMaxSize) < kLimitTolerance) {
        size = kMaxSize;
    }
    return from_number(size);
}

Millimetres UsRingSize::inner_diameter() const noexcept {
    return Millimetres{kDiameterAtZero + (kMmPerSize * size_)};
}

Millimetres UsRingSize::inner_circumference() const noexcept {
    return Millimetres{std::numbers::pi * inner_diameter().value()};
}

}  // namespace lilivy::core
