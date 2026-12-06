// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/mesh.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace lilivy::core {

std::optional<Aabb> bounds(const Mesh& mesh) noexcept {
    if (mesh.positions.empty()) {
        return std::nullopt;
    }
    Aabb box{.min = mesh.positions.front(), .max = mesh.positions.front()};
    for (const Point3& point : mesh.positions) {
        box.min.x = std::min(box.min.x, point.x);
        box.min.y = std::min(box.min.y, point.y);
        box.min.z = std::min(box.min.z, point.z);
        box.max.x = std::max(box.max.x, point.x);
        box.max.y = std::max(box.max.y, point.y);
        box.max.z = std::max(box.max.z, point.z);
    }
    return box;
}

std::vector<MeshEdge> boundary_edges(const Mesh& mesh) {
    std::vector<MeshEdge> edges;
    edges.reserve(mesh.triangles.size() * 3);
    for (const auto& [a, b, c] : mesh.triangles) {
        // A triangle that repeats an index has no area, and its edges are not
        // edges: one would join a position to itself, and the other two
        // would cancel each other and hide a border lying along them.
        if (a == b || b == c || c == a) {
            continue;
        }
        for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}}) {
            edges.push_back({std::min(from, to), std::max(from, to)});
        }
    }
    std::ranges::sort(edges);

    // A run of equal edges is one edge shared by that many triangles.
    std::vector<MeshEdge> boundary;
    for (std::size_t first = 0; first < edges.size();) {
        std::size_t next = first + 1;
        while (next < edges.size() && edges.at(next) == edges.at(first)) {
            ++next;
        }
        if (next - first == 1) {
            boundary.push_back(edges.at(first));
        }
        first = next;
    }
    return boundary;
}

}  // namespace lilivy::core
