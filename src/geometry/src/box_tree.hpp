// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: a tree of boxes, by which the few things of
// many that are near a place are found without looking at each.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "lilivy/core/mesh.hpp"

namespace lilivy::geometry::detail {

/// Boxes, each around a thing its index names, in a tree: a node holds the
/// boxes of a run of `items()`, and its two halves follow it. The nodes are
/// in the order a walk from the root meets them, so a walk goes from one to
/// the next, or past all of a node's own to `after`, and needs no stack.
class BoxTree {
public:
    /// A node: the box around its run of `items()`, from `first` to before
    /// `last`, and the node to go on to when nothing of this one matters.
    struct Node {
        core::Aabb box{};
        std::uint32_t first = 0;
        std::uint32_t last = 0;
        std::uint32_t after = 0;
    };

    /// The tree of `boxes`. Cost: their number times its logarithm.
    explicit BoxTree(std::span<const core::Aabb> boxes);

    [[nodiscard]] std::span<const Node> nodes() const { return nodes_; }
    [[nodiscard]] std::span<const std::uint32_t> items() const { return items_; }

    /// Whether the node at `index` is not divided further: the next node, if
    /// any, is not its own.
    [[nodiscard]] bool is_leaf(std::size_t index) const { return nodes_[index].after == index + 1; }

    /// Calls `visit` with the index of each box given that meets `around`, and
    /// of some beside it that do not.
    template <typename Visit>
    void near(const core::Aabb& around, const Visit& visit) const {
        for (std::size_t at = 0; at < nodes_.size();) {
            const Node& node = nodes_[at];
            if (!meet(node.box, around)) {
                at = node.after;
                continue;
            }
            if (is_leaf(at)) {
                for (const std::uint32_t item :
                     items().subspan(node.first, node.last - node.first)) {
                    std::invoke(visit, item);
                }
            }
            ++at;
        }
    }

    /// Whether the boxes `one` and `other` share a point.
    [[nodiscard]] static bool meet(const core::Aabb& one, const core::Aabb& other) {
        return one.min.x <= other.max.x && other.min.x <= one.max.x && one.min.y <= other.max.y &&
               other.min.y <= one.max.y && one.min.z <= other.max.z && other.min.z <= one.max.z;
    }

private:
    std::vector<std::uint32_t> items_;
    std::vector<Node> nodes_;
};

}  // namespace lilivy::geometry::detail
