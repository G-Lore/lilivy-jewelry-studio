// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: how much a small file can make of what it
// names more than once, counted before anything walks it all.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace lilivy::geometry::detail {

/// What a graph of parts comes to once written out as a tree, each part as
/// often as it is named.
struct Expansion {
    /// The leaves of the tree: the ways from a part that none names down to
    /// one that names none.
    std::uintmax_t leaves = 0;
    /// The parts on the longest way down.
    std::size_t depth = 0;
};

/// The parts that each part names, by their index, one as often as it is
/// named.
using Parts = std::vector<std::vector<std::size_t>>;

/// The expansion of `parts`, in time that grows with what is named and not
/// with what it comes to, and with no recursion. `leaves` stops growing at
/// `cap`. Nothing if a part holds itself, at any depth.
[[nodiscard]] std::optional<Expansion> expansion_of(const Parts& parts, std::uintmax_t cap);

}  // namespace lilivy::geometry::detail
