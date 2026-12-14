// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/ring_size.hpp"

#include <charconv>
#include <cmath>
#include <expected>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "keys.hpp"

namespace lilivy::core {

namespace {

// US ring size scale: inner diameter (mm) = kDiameterAtZero + kMmPerSize * size.
// Size 0 = 11.63 mm, each whole size adds 0.8128 mm (0.032 in).
constexpr double kDiameterAtZero = 11.63;
constexpr double kMmPerSize = 0.8128;
constexpr double kLimitTolerance = 1e-9;
constexpr double kQuartersPerSize = 4.0;

// UK/Ireland/Australia (BS 6820:1987): C is 40 mm round the inside, and
// each letter adds 1.25 mm, so A, two letters below, is 37.5 mm.
constexpr double kUkAtA = 37.5;
constexpr double kUkPerLetter = 1.25;
constexpr int kUkLetters = 26;
constexpr std::string_view kHalf = "1/2";
constexpr double kHalfLetter = 0.5;
constexpr double kHalvesPerLetter = 2.0;

// Japan: size 1 is 13.0 mm across the inside; each size adds 1/3 mm.
constexpr double kJpDiameterAtOne = 13.0;
constexpr double kJpPerSize = 1.0 / 3.0;
constexpr int kJpLargest = 30;

constexpr double kPi = std::numbers::pi;

/// `text`, all of it, as a number: digits with an optional point, no sign
/// and no exponent (from_chars also reads `-`, `inf` and `nan`, and `1e1`
/// unless told the format is fixed).
std::optional<double> number_of(std::string_view text) noexcept {
    const auto is_digit = [](char character) { return character >= '0' && character <= '9'; };
    if (text.empty() || (!is_digit(text.front()) && text.front() != '.')) {
        return std::nullopt;
    }
    double value = 0.0;
    const char* const end = std::to_address(text.end());
    const auto [rest, error] =
        std::from_chars(std::to_address(text.begin()), end, value, std::chars_format::fixed);
    if (error != std::errc{} || rest != end) {
        return std::nullopt;
    }
    return value;
}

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
    return Millimetres{kPi * inner_diameter().value()};
}

std::expected<RingSize, RingSizeError> RingSize::from_circumference(
    Millimetres circumference) noexcept {
    const double value = circumference.value();
    if (!std::isfinite(value)) {
        return std::unexpected{RingSizeError::NotFinite};
    }
    if (value < kMinCircumference || value > kMaxCircumference) {
        return std::unexpected{RingSizeError::OutOfRange};
    }
    return RingSize{circumference};
}

std::expected<RingSize, RingSizeError> RingSize::from_diameter(Millimetres diameter) noexcept {
    return from_circumference(Millimetres{kPi * diameter.value()});
}

RingSize RingSize::from_us(const UsRingSize& size) noexcept {
    // US 0 to 16 is 36.5 mm to 77.4 mm round, inside the range.
    return RingSize{size.inner_circumference()};
}

std::expected<RingSize, RingSizeError> RingSize::from_uk(std::string_view letter) noexcept {
    if (letter.empty()) {
        return std::unexpected{RingSizeError::Malformed};
    }
    const char first = detail::lower(letter.front());
    std::string_view rest = letter.substr(1);
    double half = 0.0;
    if (rest == kHalf) {
        half = kHalfLetter;
        rest = {};
    }
    if (first < 'a' || first > 'z' || !rest.empty()) {
        return std::unexpected{RingSizeError::Malformed};
    }
    const double index = static_cast<double>(first - 'a') + half;
    return from_circumference(Millimetres{kUkAtA + (kUkPerLetter * index)});
}

std::expected<RingSize, RingSizeError> RingSize::from_iso(double millimetres) noexcept {
    return from_circumference(Millimetres{millimetres});
}

std::expected<RingSize, RingSizeError> RingSize::from_jp(double number) noexcept {
    if (!std::isfinite(number)) {
        return std::unexpected{RingSizeError::NotFinite};
    }
    if (number < 1.0 || number > static_cast<double>(kJpLargest)) {
        return std::unexpected{RingSizeError::OutOfRange};
    }
    if (number != std::round(number)) {
        return std::unexpected{RingSizeError::NotOnScale};
    }
    return from_diameter(Millimetres{kJpDiameterAtOne + (kJpPerSize * (number - 1.0))});
}

Millimetres RingSize::diameter() const noexcept {
    return Millimetres{circumference_.value() / kPi};
}

std::optional<UsRingSize> RingSize::us() const noexcept {
    const double size = (diameter().value() - kDiameterAtZero) / kMmPerSize;
    const double quarter = std::round(size * kQuartersPerSize) / kQuartersPerSize;
    const auto nearest = UsRingSize::from_number(quarter);
    if (!nearest) {
        return std::nullopt;
    }
    return *nearest;
}

std::optional<std::string> RingSize::uk() const {
    // In half letters from A.
    const double halves =
        std::round(kHalvesPerLetter * (circumference_.value() - kUkAtA) / kUkPerLetter);
    if (halves < 0.0 || halves >= kHalvesPerLetter * kUkLetters) {
        return std::nullopt;
    }
    const auto count = static_cast<int>(halves);
    std::string name(1, static_cast<char>('A' + (count / 2)));
    if (count % 2 != 0) {
        name += kHalf;
    }
    return name;
}

int RingSize::iso() const noexcept { return static_cast<int>(std::lround(circumference_.value())); }

std::optional<int> RingSize::jp() const noexcept {
    const double size = std::round(((diameter().value() - kJpDiameterAtOne) / kJpPerSize) + 1.0);
    if (size < 1.0 || size > static_cast<double>(kJpLargest)) {
        return std::nullopt;
    }
    return static_cast<int>(size);
}

std::expected<RingSize, RingSizeError> parse_ring_size(std::string_view scale,
                                                       std::string_view value) {
    if (detail::same_letters(scale, "uk")) {
        return RingSize::from_uk(value);
    }
    const bool us = detail::same_letters(scale, "us");
    const bool iso = detail::same_letters(scale, "iso");
    const bool jp = detail::same_letters(scale, "jp");
    if (!us && !iso && !jp) {
        return std::unexpected{RingSizeError::UnknownScale};
    }
    const std::optional<double> number = number_of(value);
    if (!number) {
        return std::unexpected{RingSizeError::Malformed};
    }
    if (iso) {
        return RingSize::from_iso(*number);
    }
    if (jp) {
        return RingSize::from_jp(*number);
    }
    return UsRingSize::from_number(*number).transform(
        [](const UsRingSize& size) { return RingSize::from_us(size); });
}

}  // namespace lilivy::core
