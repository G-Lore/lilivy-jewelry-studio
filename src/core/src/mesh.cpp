// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/mesh.hpp"

#include <algorithm>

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

}  // namespace lilivy::core
