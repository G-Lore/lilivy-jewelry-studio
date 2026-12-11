// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/alloy.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <expected>
#include <string_view>

namespace lilivy::core {

namespace {

/// Cubic millimetres in a cubic centimetre.
constexpr double kCubicMillimetresPerCubicCentimetre = 1000.0;

constexpr char lower(char letter) noexcept {
    return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
}

constexpr bool same_letters(std::string_view typed, std::string_view key) noexcept {
    return std::ranges::equal(typed, key,
                              [](char lhs, char rhs) { return lower(lhs) == lower(rhs); });
}

// The table is in enum order, so that `facts` can index it.
constexpr bool in_enum_order() noexcept {
    for (std::size_t index = 0; index < kAlloys.size(); ++index) {
        if (static_cast<std::size_t>(kAlloys.at(index).alloy) != index) {
            return false;
        }
    }
    return true;
}
static_assert(in_enum_order(), "kAlloys must list the alloys in enum order");

}  // namespace

const AlloyFacts& facts(Alloy alloy) noexcept {
    const auto index = static_cast<std::size_t>(alloy);
    if (index >= kAlloys.size()) {
        std::abort();  // An enum value past the table: no factory makes one.
    }
    return kAlloys.at(index);
}

std::expected<Alloy, AlloyError> parse_alloy(std::string_view name) noexcept {
    // An index rather than the iterator itself: an array's iterator is a
    // pointer in libstdc++ and a class in MSVC's library, and no one `auto`
    // spelling of it suits both compilers and clang-tidy.
    const auto index = static_cast<std::size_t>(std::ranges::distance(
        kAlloys.begin(), std::ranges::find_if(kAlloys, [name](const AlloyFacts& each) {
            return same_letters(name, each.key);
        })));
    if (index >= kAlloys.size()) {
        return std::unexpected(AlloyError::Unknown);
    }
    return kAlloys.at(index).alloy;
}

Grams casting_weight(double volume_mm3, Alloy alloy) noexcept {
    return Grams{volume_mm3 * facts(alloy).density / kCubicMillimetresPerCubicCentimetre};
}

}  // namespace lilivy::core
