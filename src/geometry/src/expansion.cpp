// SPDX-License-Identifier: GPL-3.0-or-later
#include "expansion.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace lilivy::geometry::detail {

std::optional<Expansion> expansion_of(const Parts& parts, std::uintmax_t cap) {
    // From the parts that name none up: a part is summed once all it names
    // are, so each once.
    std::vector<std::vector<std::size_t>> named_by(parts.size());
    std::vector<std::size_t> waits_for(parts.size());
    std::vector<std::size_t> ready;
    for (std::size_t part = 0; part < parts.size(); ++part) {
        waits_for[part] = parts[part].size();
        if (parts[part].empty()) {
            ready.push_back(part);
        }
        for (const std::size_t below : parts[part]) {
            named_by.at(below).push_back(part);
        }
    }
    std::vector<Expansion> each(parts.size());
    Expansion whole;
    std::size_t summed = 0;
    while (!ready.empty()) {
        const std::size_t part = ready.back();
        ready.pop_back();
        ++summed;
        Expansion& own = each[part];
        own.leaves = std::max<std::uintmax_t>(own.leaves, 1);
        ++own.depth;
        whole.depth = std::max(whole.depth, own.depth);
        if (named_by[part].empty()) {
            whole.leaves = std::min(whole.leaves + own.leaves, cap);
        }
        for (const std::size_t above : named_by[part]) {
            each[above].leaves = std::min(each[above].leaves + own.leaves, cap);
            each[above].depth = std::max(each[above].depth, own.depth);
            if (--waits_for[above] == 0) {
                ready.push_back(above);
            }
        }
    }
    if (summed != parts.size()) {
        return std::nullopt;  // What is left waits for itself.
    }
    return whole;
}

}  // namespace lilivy::geometry::detail
