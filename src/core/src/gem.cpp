// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/gem.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <expected>
#include <iterator>
#include <memory>
#include <optional>
#include <string_view>
#include <system_error>

#include "keys.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

namespace {

/// How far apart, against the length, a length and a width may be and
/// still count as one diameter.
constexpr double kSameSide = 1e-9;

// The round brilliant's standard proportions; their sources are in the
// comment of `standard_proportions` (gem.hpp) and in docs/gems.md.
constexpr ProportionValues kRoundBrilliant{.table = 0.56,
                                           .crown_angle = Degrees{34.5},
                                           .pavilion_angle = Degrees{40.75},
                                           .girdle = 0.03,
                                           .star = 0.50,
                                           .lower_half = 0.80,
                                           .culet = 0.0};

// The fancy brilliants' length over width when one number is given; their
// sources are in the comment of `standard_ratio` (gem.hpp) and docs/gems.md.
constexpr double kOvalRatio = 1.45;
constexpr double kPearRatio = 1.60;
constexpr double kMarquiseRatio = 2.00;
// The longest each is made against its width; gem.hpp says how they were
// found.
constexpr double kLongestOval = 3.5;
constexpr double kLongestCushion = 4.0;
constexpr double kLongestPear = 1.8;
constexpr double kLongestMarquise = 2.5;
constexpr double kLongestHeart = 1.6;

constexpr bool is_digit(char letter) noexcept { return letter >= '0' && letter <= '9'; }

bool in_size_range(double value) noexcept {
    return value >= GemSize::kMinimum && value <= GemSize::kMaximum;
}

bool within(double value, double minimum, double maximum) noexcept {
    return value >= minimum && value <= maximum;
}

// The table is in enum order, so that `facts` can index it.
constexpr bool in_enum_order() noexcept {
    for (std::size_t index = 0; index < kCuts.size(); ++index) {
        if (static_cast<std::size_t>(kCuts.at(index).cut) != index) {
            return false;
        }
    }
    return true;
}
static_assert(in_enum_order(), "kCuts must list the cuts in enum order");

/// `text`, all of it, as a number: digits with an optional point, no sign
/// and no exponent (from_chars also reads `-`, `inf` and `nan`, and `1e1`
/// unless told the format is fixed).
std::optional<double> number_of(std::string_view text) noexcept {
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

const CutFacts& facts(Cut cut) noexcept {
    const auto index = static_cast<std::size_t>(cut);
    if (index >= kCuts.size()) {
        std::abort();  // An enum value past the table: no factory makes one.
    }
    return kCuts.at(index);
}

std::optional<Cut> parse_cut(std::string_view key) noexcept {
    // An index rather than the iterator itself, as `parse_alloy` explains.
    const auto index = static_cast<std::size_t>(std::ranges::distance(
        kCuts.begin(), std::ranges::find_if(kCuts, [key](const CutFacts& each) {
            return detail::same_letters(key, each.key);
        })));
    if (index >= kCuts.size()) {
        return std::nullopt;
    }
    return kCuts.at(index).cut;
}

std::expected<GemSize, GemError> GemSize::diameter(Millimetres diameter) noexcept {
    if (!std::isfinite(diameter.value())) {
        return std::unexpected{GemError::NotFinite};
    }
    if (!in_size_range(diameter.value())) {
        return std::unexpected{GemError::SizeOutOfRange};
    }
    return GemSize{diameter, diameter, true};
}

std::expected<GemSize, GemError> GemSize::length_width(Millimetres length,
                                                       Millimetres width) noexcept {
    if (!std::isfinite(length.value()) || !std::isfinite(width.value())) {
        return std::unexpected{GemError::NotFinite};
    }
    if (!in_size_range(length.value()) || !in_size_range(width.value())) {
        return std::unexpected{GemError::SizeOutOfRange};
    }
    if (length < width) {
        return std::unexpected{GemError::Ratio};
    }
    return GemSize{length, width, false};
}

std::expected<GemSize, GemError> parse_gem_size(std::string_view text) noexcept {
    const auto separator = text.find_first_of("xX");
    if (separator == std::string_view::npos) {
        const std::optional<double> diameter = number_of(text);
        if (!diameter) {
            return std::unexpected{GemError::Malformed};
        }
        return GemSize::diameter(Millimetres{*diameter});
    }
    const std::optional<double> typed_length = number_of(text.substr(0, separator));
    const std::optional<double> typed_width = number_of(text.substr(separator + 1));
    if (!typed_length || !typed_width) {
        return std::unexpected{GemError::Malformed};
    }
    return GemSize::length_width(Millimetres{*typed_length}, Millimetres{*typed_width});
}

std::expected<Proportions, GemError> Proportions::make(const ProportionValues& values) noexcept {
    const bool finite = std::isfinite(values.table) && std::isfinite(values.crown_angle.value()) &&
                        std::isfinite(values.pavilion_angle.value()) &&
                        std::isfinite(values.girdle) && std::isfinite(values.star) &&
                        std::isfinite(values.lower_half) && std::isfinite(values.culet);
    if (!finite) {
        return std::unexpected{GemError::NotFinite};
    }
    const bool in_range =
        within(values.table, kTableMinimum, kTableMaximum) &&
        within(values.crown_angle.value(), kCrownAngleMinimum, kCrownAngleMaximum) &&
        within(values.pavilion_angle.value(), kPavilionAngleMinimum, kPavilionAngleMaximum) &&
        within(values.girdle, kGirdleMinimum, kGirdleMaximum) &&
        within(values.star, kStarMinimum, kStarMaximum) &&
        within(values.lower_half, kLowerHalfMinimum, kLowerHalfMaximum) &&
        within(values.culet, 0.0, kCuletMaximum);
    if (!in_range) {
        return std::unexpected{GemError::ProportionsOutOfRange};
    }
    return Proportions{values};
}

std::optional<Proportions> standard_proportions(Cut cut) noexcept {
    switch (cut) {
        case Cut::RoundBrilliant:
        case Cut::Oval:
        case Cut::Pear:
        case Cut::Marquise:
        case Cut::Cushion:
        case Cut::Heart:
            // The fancy brilliants take the round's: gem.hpp says why.
            return Proportions{kRoundBrilliant};
        case Cut::Emerald:
        case Cut::Asscher:
        case Cut::Baguette:
        case Cut::Princess:
        case Cut::RoundCabochon:
        case Cut::OvalCabochon:
            return std::nullopt;
    }
    return std::nullopt;  // Not reached: every cut is handled above.
}

std::optional<double> standard_ratio(Cut cut) noexcept {
    // Sources in the comment of `standard_ratio` (gem.hpp) and in docs/gems.md.
    switch (cut) {
        case Cut::RoundBrilliant:
        case Cut::Cushion:
        case Cut::Heart:
            return 1.0;
        case Cut::Oval:
            return kOvalRatio;
        case Cut::Pear:
            return kPearRatio;
        case Cut::Marquise:
            return kMarquiseRatio;
        case Cut::Emerald:
        case Cut::Asscher:
        case Cut::Baguette:
        case Cut::Princess:
        case Cut::RoundCabochon:
        case Cut::OvalCabochon:
            return std::nullopt;
    }
    return std::nullopt;  // Not reached: every cut is handled above.
}

std::optional<double> maximum_ratio(Cut cut) noexcept {
    switch (cut) {
        case Cut::RoundBrilliant:
            return 1.0;
        case Cut::Oval:
            return kLongestOval;
        case Cut::Cushion:
            return kLongestCushion;
        case Cut::Pear:
            return kLongestPear;
        case Cut::Marquise:
            return kLongestMarquise;
        case Cut::Heart:
            return kLongestHeart;
        case Cut::Emerald:
        case Cut::Asscher:
        case Cut::Baguette:
        case Cut::Princess:
        case Cut::RoundCabochon:
        case Cut::OvalCabochon:
            return std::nullopt;
    }
    return std::nullopt;  // Not reached: every cut is handled above.
}

std::expected<Gem, GemError> Gem::make(Cut cut, const GemSize& size, GemMaterial material,
                                       const Frame& frame) noexcept {
    const std::optional<Proportions> standard = standard_proportions(cut);
    if (!standard) {
        return std::unexpected{GemError::NotYetSupported};
    }
    return make(cut, size, material, frame, *standard);
}

std::expected<Gem, GemError> Gem::make(Cut cut, const GemSize& size, GemMaterial material,
                                       const Frame& frame,
                                       const Proportions& proportions) noexcept {
    const std::optional<double> ratio = standard_ratio(cut);
    if (!ratio) {
        return std::unexpected{GemError::NotYetSupported};
    }
    if (cut == Cut::RoundBrilliant) {
        const double long_side = size.length().value();
        if (long_side - size.width().value() > kSameSide * long_side) {
            return std::unexpected{GemError::Ratio};  // A round has one diameter.
        }
        return Gem{cut, size, material, frame, proportions};
    }
    if (!size.is_diameter()) {
        const double longest = maximum_ratio(cut).value_or(1.0) * size.width().value();
        if (size.length().value() - longest > kSameSide * longest) {
            // Longer, its facets no longer keep their layout (gem.hpp).
            return std::unexpected{GemError::Ratio};
        }
        return Gem{cut, size, material, frame, proportions};
    }
    // One number for a fancy stone: its length, the width from the ratio.
    const std::expected<GemSize, GemError> sized =
        GemSize::length_width(size.length(), Millimetres{size.length().value() / *ratio});
    if (!sized) {
        return std::unexpected{sized.error()};
    }
    return Gem{cut, *sized, material, frame, proportions};
}

Millimetres Gem::girdle_thickness() const noexcept {
    return Millimetres{
        std::max(proportions_.values().girdle * size_.width().value(), kMinimumGirdle)};
}

namespace {

bool same(const Point3& lhs, const Point3& rhs) noexcept {
    return lhs.x == rhs.x && lhs.y == rhs.y && lhs.z == rhs.z;
}

bool same(const Vector3& lhs, const Vector3& rhs) noexcept {
    return lhs.x == rhs.x && lhs.y == rhs.y && lhs.z == rhs.z;
}

bool same(const ProportionValues& lhs, const ProportionValues& rhs) noexcept {
    return lhs.table == rhs.table && lhs.crown_angle.value() == rhs.crown_angle.value() &&
           lhs.pavilion_angle.value() == rhs.pavilion_angle.value() && lhs.girdle == rhs.girdle &&
           lhs.star == rhs.star && lhs.lower_half == rhs.lower_half && lhs.culet == rhs.culet;
}

}  // namespace

bool operator==(const Gem& lhs, const Gem& rhs) noexcept {
    return lhs.cut_ == rhs.cut_ && lhs.material_ == rhs.material_ &&
           lhs.size_.length().value() == rhs.size_.length().value() &&
           lhs.size_.width().value() == rhs.size_.width().value() &&
           lhs.size_.is_diameter() == rhs.size_.is_diameter() &&
           same(lhs.frame_.origin(), rhs.frame_.origin()) && same(lhs.frame_.x(), rhs.frame_.x()) &&
           same(lhs.frame_.y(), rhs.frame_.y()) && same(lhs.frame_.z(), rhs.frame_.z()) &&
           same(lhs.proportions_.values(), rhs.proportions_.values());
}

std::expected<Gem, GemError> transformed(const Gem& gem, const Transform& transform) noexcept {
    const Frame& frame = gem.frame();
    const std::expected<Frame, FrameError> moved = Frame::make(
        transform.apply(frame.origin()), transform.apply(frame.z()), transform.apply(frame.x()));
    if (!moved) {
        return std::unexpected{GemError::NotFinite};
    }
    const double factor = transform.scale_factor();
    const Millimetres scaled_length{gem.size().length().value() * factor};
    const Millimetres scaled_width{gem.size().width().value() * factor};
    const std::expected<GemSize, GemError> size =
        gem.size().is_diameter() ? GemSize::diameter(scaled_length)
                                 : GemSize::length_width(scaled_length, scaled_width);
    if (!size) {
        return std::unexpected{size.error()};
    }
    return Gem::make(gem.cut(), *size, gem.material(), *moved, gem.proportions());
}

}  // namespace lilivy::core
