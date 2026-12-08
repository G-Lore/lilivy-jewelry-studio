// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <compare>

namespace lilivy::core {

/// A length in millimetres.
///
/// Strong type: a raw `double` can never be passed where a length is
/// expected, which prevents unit mix-ups (mm vs. inches vs. ring sizes).
class Millimetres final {
public:
    constexpr explicit Millimetres(double value) noexcept : value_{value} {}

    [[nodiscard]] constexpr double value() const noexcept { return value_; }

    /// Ordering only. Exact equality of two computed lengths is almost never
    /// what is meant (0.1 + 0.2 != 0.3), so `==` is deleted: compare with an
    /// explicit tolerance instead (CODING_STANDARD.md §4).
    friend constexpr auto operator<=>(const Millimetres& lhs,
                                      const Millimetres& rhs) noexcept = default;
    friend constexpr bool operator==(const Millimetres& lhs, const Millimetres& rhs) = delete;

private:
    double value_;
};

/// An angle in degrees.
///
/// Strong type, as `Millimetres` is: an angle in degrees never goes where
/// one in radians, or a length, is expected. Ordering only, for the same
/// reason as a length's.
class Degrees final {
public:
    constexpr explicit Degrees(double value) noexcept : value_{value} {}

    [[nodiscard]] constexpr double value() const noexcept { return value_; }

    friend constexpr auto operator<=>(const Degrees& lhs, const Degrees& rhs) noexcept = default;
    friend constexpr bool operator==(const Degrees& lhs, const Degrees& rhs) = delete;

private:
    double value_;
};

}  // namespace lilivy::core
