// SPDX-License-Identifier: GPL-3.0-or-later
#include "box_tree.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <utility>
#include <vector>

#include "lilivy/core/mesh.hpp"

namespace lilivy::geometry::detail {

namespace {

/// The most boxes a node holds undivided: to look at a few is quicker than
/// to go through nodes that hold one each.
constexpr std::uint32_t kLeaf = 8;

/// The smallest box around `one` and `other`.
core::Aabb around(const core::Aabb& one, const core::Aabb& other) {
    return {.min = {.x = std::min(one.min.x, other.min.x),
                    .y = std::min(one.min.y, other.min.y),
                    .z = std::min(one.min.z, other.min.z)},
            .max = {.x = std::max(one.max.x, other.max.x),
                    .y = std::max(one.max.y, other.max.y),
                    .z = std::max(one.max.z, other.max.z)}};
}

/// Twice the middle of `box` along `axis`: 0 for x, 1 for y, 2 for z.
double middle(const core::Aabb& box, std::size_t axis) {
    const std::array<double, 3> sums{box.min.x + box.max.x, box.min.y + box.max.y,
                                     box.min.z + box.max.z};
    return sums.at(axis);
}

/// The axis `box` is longest along.
std::size_t longest(const core::Aabb& box) {
    const std::array<double, 3> sides{box.max.x - box.min.x, box.max.y - box.min.y,
                                      box.max.z - box.min.z};
    return static_cast<std::size_t>(
        std::ranges::distance(sides.begin(), std::ranges::max_element(sides)));
}

}  // namespace

BoxTree::BoxTree(std::span<const core::Aabb> boxes) : items_(boxes.size()) {
    std::ranges::iota(items_, std::uint32_t{0});
    // The runs still to make nodes of, the next one last.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> runs;
    if (!boxes.empty()) {
        runs.emplace_back(0, static_cast<std::uint32_t>(boxes.size()));
    }
    while (!runs.empty()) {
        const auto [first, last] = runs.back();
        runs.pop_back();
        const std::span<std::uint32_t> run = std::span{items_}.subspan(first, last - first);
        const core::Aabb box =
            std::accumulate(run.begin(), run.end(), boxes[run.front()],
                            [&boxes](const core::Aabb& so_far, std::uint32_t item) {
                                return around(so_far, boxes[item]);
                            });
        nodes_.push_back({.box = box, .first = first, .last = last, .after = 0});
        if (run.size() > kLeaf) {
            const std::size_t axis = longest(box);
            const std::size_t half = run.size() / 2;
            // By index where two are level, so that every platform divides alike.
            std::ranges::nth_element(run, run.begin() + static_cast<std::ptrdiff_t>(half),
                                     [&](std::uint32_t one, std::uint32_t other) {
                                         return std::pair{middle(boxes[one], axis), one} <
                                                std::pair{middle(boxes[other], axis), other};
                                     });
            const auto between = first + static_cast<std::uint32_t>(half);
            runs.emplace_back(between, last);
            runs.emplace_back(first, between);
        }
    }
    // A node's own are those that follow it and start before it ends.
    std::vector<std::uint32_t> open;
    for (std::uint32_t at = 0; at < nodes_.size(); ++at) {
        while (!open.empty() && nodes_[open.back()].last <= nodes_[at].first) {
            nodes_[open.back()].after = at;
            open.pop_back();
        }
        open.push_back(at);
    }
    for (const std::uint32_t at : open) {
        nodes_[at].after = static_cast<std::uint32_t>(nodes_.size());
    }
}

}  // namespace lilivy::geometry::detail
