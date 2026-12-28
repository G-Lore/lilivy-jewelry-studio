// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/ring_size.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <expected>
#include <iterator>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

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
constexpr int kJpSmallest = 1;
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

/// How finely `size`, as its scale writes it, divides that scale: 0 for a whole
/// size, more for a half (`6.5`, `N1/2`), and more still for a quarter.
std::size_t fineness(std::string_view size) noexcept {
    const std::size_t part = size.find_first_of("./");
    return part == std::string_view::npos ? 0 : size.size() - part;
}

/// How far the ring of the size `each` of `scale`, one it lists, is from
/// `ring`, in millimetres round.
double distance(RingScale scale, std::string_view each, const RingSize& ring) {
    const auto listed = parse_ring_size(ring_scale_key(scale), each);
    return listed ? std::abs(listed->circumference().value() - ring.circumference().value())
                  : RingSize::kMaxCircumference;
}

/// The one of `ring_sizes(scale)` nearest to `ring`, the smaller of two as
/// near.
std::string nearest_ring_size(RingScale scale, const RingSize& ring) {
    const std::vector<std::string> sizes = ring_sizes(scale);
    return *std::ranges::min_element(
        sizes, {}, [scale, &ring](const std::string& each) { return distance(scale, each, ring); });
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
    if (number < static_cast<double>(kJpSmallest) || number > static_cast<double>(kJpLargest)) {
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
    if (size < static_cast<double>(kJpSmallest) || size > static_cast<double>(kJpLargest)) {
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

std::string_view ring_scale_key(RingScale scale) noexcept {
    switch (scale) {
        case RingScale::Us:
            return "us";
        case RingScale::Uk:
            return "uk";
        case RingScale::Iso:
            return "iso";
        case RingScale::Jp:
            return "jp";
    }
    std::unreachable();
}

std::vector<std::string> ring_sizes(RingScale scale) {
    std::vector<std::string> sizes;
    const auto whole = [&sizes](int smallest, int largest) {
        for (int size = smallest; size <= largest; ++size) {
            sizes.push_back(std::to_string(size));
        }
    };
    switch (scale) {
        case RingScale::Us: {
            constexpr std::array<std::string_view, 4> kQuarters{"", ".25", ".5", ".75"};
            constexpr auto kLargest = static_cast<int>(UsRingSize::kMaxSize);
            for (int size = static_cast<int>(UsRingSize::kMinSize); size < kLargest; ++size) {
                std::ranges::transform(kQuarters, std::back_inserter(sizes),
                                       [size](std::string_view quarter) {
                                           return std::to_string(size).append(quarter);
                                       });
            }
            sizes.push_back(std::to_string(kLargest));
            break;
        }
        case RingScale::Uk:
            for (int letter = 0; letter < kUkLetters; ++letter) {
                const std::string name(1, static_cast<char>('A' + letter));
                sizes.push_back(name);
                sizes.push_back(name + std::string{kHalf});
            }
            break;
        case RingScale::Iso:
            whole(static_cast<int>(RingSize::kMinCircumference),
                  static_cast<int>(RingSize::kMaxCircumference));
            break;
        case RingScale::Jp:
            whole(kJpSmallest, kJpLargest);
            break;
    }
    return sizes;
}

std::expected<std::string, RingSizeError> convert_ring_size(RingScale from, std::string_view value,
                                                            RingScale to) {
    const auto ring = parse_ring_size(ring_scale_key(from), value);
    if (!ring) {
        return std::unexpected{ring.error()};
    }
    const std::string same = nearest_ring_size(from, *ring);
    std::vector<std::string> sizes = ring_sizes(to);
    const auto differs = [from, to, &same](const std::string& each) {
        const auto listed = parse_ring_size(ring_scale_key(to), each);
        return !listed || nearest_ring_size(from, *listed) != same;
    };
    if (std::ranges::all_of(sizes, differs)) {
        return nearest_ring_size(to, *ring);
    }
    std::erase_if(sizes, differs);
    return *std::ranges::min_element(sizes, {}, [to, &ring](const std::string& each) {
        return std::pair{fineness(each), distance(to, each, *ring)};
    });
}

}  // namespace lilivy::core
