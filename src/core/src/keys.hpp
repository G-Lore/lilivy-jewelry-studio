// SPDX-License-Identifier: GPL-3.0-or-later
// How a typed name is matched against a table's keys (`18k-yellow`,
// `diamond`, `round`): internal to the core library.
#pragma once

#include <algorithm>
#include <string_view>

namespace lilivy::core::detail {

/// `letter` in lower case, if it is an ASCII capital; else as it is.
constexpr char lower(char letter) noexcept {
    return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
}

/// Whether `typed` is `key`, ASCII letters in either case: the command line
/// forgives a letter's case.
constexpr bool same_letters(std::string_view typed, std::string_view key) noexcept {
    return std::ranges::equal(typed, key,
                              [](char lhs, char rhs) { return lower(lhs) == lower(rhs); });
}

}  // namespace lilivy::core::detail
