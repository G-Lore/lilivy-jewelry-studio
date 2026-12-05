// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <expected>

#include "lilivy/core/units.hpp"

namespace lilivy::core {

/// Why a ring size could not be created.
enum class RingSizeError : std::uint8_t {
    NotFinite,   ///< The input was NaN or infinite.
    OutOfRange,  ///< The input is outside the supported size range.
};

/// A US/Canada ring size.
///
/// Instances can only be obtained through the factory functions, so every
/// `UsRingSize` is valid by construction (no invalid state to check later).
class UsRingSize final {
public:
    static constexpr double kMinSize = 0.0;
    static constexpr double kMaxSize = 16.0;

    /// Creates a ring size from its US number (e.g. 7, 7.25, 7.5).
    [[nodiscard]] static std::expected<UsRingSize, RingSizeError> from_number(double size) noexcept;

    /// Creates the ring size that matches an inner diameter.
    [[nodiscard]] static std::expected<UsRingSize, RingSizeError> from_inner_diameter(
        Millimetres diameter) noexcept;

    [[nodiscard]] double number() const noexcept { return size_; }
    [[nodiscard]] Millimetres inner_diameter() const noexcept;
    [[nodiscard]] Millimetres inner_circumference() const noexcept;

private:
    explicit UsRingSize(double size) noexcept : size_{size} {}

    double size_;
};

}  // namespace lilivy::core
