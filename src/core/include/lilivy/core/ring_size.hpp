// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lilivy/core/units.hpp"

namespace lilivy::core {

/// Why a ring size could not be created.
enum class RingSizeError : std::uint8_t {
    NotFinite,     ///< The input was NaN or infinite.
    OutOfRange,    ///< The input is outside the supported size range.
    NotOnScale,    ///< A number between the scale's sizes (Japan has whole sizes only).
    UnknownScale,  ///< Not one of the scales `parse_ring_size` reads.
    Malformed,     ///< Not a size as the scale writes one (`7.25`, `N1/2`, `54`, `14`).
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

/// The size of a ring, in any scale: its inner circumference, the measure
/// ISO 8653 itself takes. Each scale is a way of writing it, and the
/// readers give the scale's size nearest to it.
///
/// The scales, and where their numbers come from:
/// - **US/Canada:** inner diameter 11.63 mm at size 0, 0.032 in
///   (0.8128 mm) more per whole size (Circular of the Bureau of
///   Standards No. 43, 1921), in quarter sizes; `UsRingSize`, which
///   takes a size between them too (7.1).
/// - **UK/Ireland/Australia:** letters A to Z with halves; size C is a
///   circumference of 40 mm and each letter adds 1.25 mm (BS 6820:1987,
///   the metric scale that replaced the 1/64 in steps of BS 1283:1945).
/// - **ISO 8653:2016:** the inner circumference in millimetres, written
///   to the nearest whole millimetre (`54`); `from_iso` takes any
///   circumference in range (54.4).
/// - **Japan:** whole sizes 1 to 30; size 1 is an inner diameter of
///   13.0 mm and each size adds 1/3 mm (the JCS scale of Japanese
///   jewellers' tables, 5 = 14.33 mm, 16 = 18.00 mm).
///
/// Valid by construction: every `RingSize` lies in the supported range.
class RingSize final {
public:
    /// The circumferences a ring size may have, in millimetres: below the
    /// smallest size and above the largest of every scale above.
    static constexpr double kMinCircumference = 36.0;
    static constexpr double kMaxCircumference = 80.0;

    /// The ring of `circumference`, inside.
    [[nodiscard]] static std::expected<RingSize, RingSizeError> from_circumference(
        Millimetres circumference) noexcept;
    /// The ring of `diameter`, inside.
    [[nodiscard]] static std::expected<RingSize, RingSizeError> from_diameter(
        Millimetres diameter) noexcept;
    /// The ring of a US size, which every US size has.
    [[nodiscard]] static RingSize from_us(const UsRingSize& size) noexcept;
    /// The ring of a UK letter, with `1/2` after it for a half (`N`,
    /// `N1/2`); either case.
    [[nodiscard]] static std::expected<RingSize, RingSizeError> from_uk(
        std::string_view letter) noexcept;
    /// The ring whose inner circumference is `millimetres`, as ISO 8653
    /// writes it.
    [[nodiscard]] static std::expected<RingSize, RingSizeError> from_iso(
        double millimetres) noexcept;
    /// The ring of a Japanese size, a whole number from 1 to 30.
    [[nodiscard]] static std::expected<RingSize, RingSizeError> from_jp(double number) noexcept;

    [[nodiscard]] Millimetres circumference() const noexcept { return circumference_; }
    [[nodiscard]] Millimetres diameter() const noexcept;

    /// The US size nearest, in quarters; none beyond sizes 0 to 16.
    [[nodiscard]] std::optional<UsRingSize> us() const noexcept;
    /// The UK size nearest, in halves (`N`, `N1/2`); none beyond A to Z1/2.
    [[nodiscard]] std::optional<std::string> uk() const;
    /// The ISO 8653 size: the circumference to the nearest millimetre.
    [[nodiscard]] int iso() const noexcept;
    /// The Japanese size nearest; none beyond sizes 1 to 30.
    [[nodiscard]] std::optional<int> jp() const noexcept;

private:
    explicit RingSize(Millimetres circumference) noexcept : circumference_{circumference} {}

    Millimetres circumference_;
};

/// The ring size `value` names in `scale`: `us`, `uk`, `iso` or `jp`,
/// either case, and the size as that scale writes it (`us 7.25`,
/// `uk N1/2`, `iso 54`, `jp 14`). Numbers are plain decimals.
[[nodiscard]] std::expected<RingSize, RingSizeError> parse_ring_size(std::string_view scale,
                                                                     std::string_view value);

/// A scale ring sizes are written in (`RingSize` says where each comes from).
enum class RingScale : std::uint8_t { Us, Uk, Iso, Jp };

/// Every scale, in enum order.
inline constexpr std::array kRingScales{RingScale::Us, RingScale::Uk, RingScale::Iso,
                                        RingScale::Jp};

/// The word `parse_ring_size` takes for `scale`: `us`, `uk`, `iso`, `jp`.
[[nodiscard]] std::string_view ring_scale_key(RingScale scale) noexcept;

/// The sizes `scale` is marked in, smallest first, as `parse_ring_size` reads
/// them: US quarters (`7.25`), UK halves (`N1/2`), and whole ISO and Japanese
/// sizes. A US or an ISO size may be typed between them; the others may not.
[[nodiscard]] std::vector<std::string> ring_sizes(RingScale scale);

/// The size of `ring_sizes(to)` that is the ring `value` names in the scale
/// `from`, as a jeweller's table has it. Where several sizes are that one size
/// of `from`, a whole one goes before a half, and a half before a quarter: ISO
/// 54 is US 7, at 54.4 mm, and not US 6 3/4, at 53.8 mm, which is nearer.
/// Where none is, the nearest, the smaller of two as near: the first or the
/// last for a ring beyond the ends of `to`.
[[nodiscard]] std::expected<std::string, RingSizeError> convert_ring_size(RingScale from,
                                                                          std::string_view value,
                                                                          RingScale to);

}  // namespace lilivy::core
