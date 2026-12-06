// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/wireframe.hpp"

#include <algorithm>
#include <optional>

#include "lilivy/core/mesh.hpp"

namespace lilivy::core {

std::optional<Aabb> bounds(const Wireframe& wireframe) noexcept {
    std::optional<Aabb> box;
    for (const Polyline& edge : wireframe.edges) {
        for (const Point3& point : edge.points) {
            if (!box) {
                box = Aabb{.min = point, .max = point};
                continue;
            }
            box->min.x = std::min(box->min.x, point.x);
            box->min.y = std::min(box->min.y, point.y);
            box->min.z = std::min(box->min.z, point.z);
            box->max.x = std::max(box->max.x, point.x);
            box->max.y = std::max(box->max.y, point.y);
            box->max.z = std::max(box->max.z, point.z);
        }
    }
    return box;
}

}  // namespace lilivy::core
