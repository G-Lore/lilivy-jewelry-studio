// SPDX-License-Identifier: GPL-3.0-or-later
#include "mesh_winding.hpp"

#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>
#include <gp_XYZ.hxx>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

#include "box_tree.hpp"
#include "lilivy/core/mesh.hpp"

namespace lilivy::geometry::detail {

namespace {

/// Half the solid angle a triangle of corners `a`, `b`, `c` makes at `eye`
/// (van Oosterom and Strackee): above 0 where it winds away from it.
double half_solid_angle(const gp_Pnt& a, const gp_Pnt& b, const gp_Pnt& c, const gp_Pnt& eye) {
    const gp_Vec to_a{eye, a};
    const gp_Vec to_b{eye, b};
    const gp_Vec to_c{eye, c};
    const double length_a = to_a.Magnitude();
    const double length_b = to_b.Magnitude();
    const double length_c = to_c.Magnitude();
    const double above = to_a.Dot(to_b.Crossed(to_c));
    const double below = (length_a * length_b * length_c) + (to_a.Dot(to_b) * length_c) +
                         (to_a.Dot(to_c) * length_b) + (to_b.Dot(to_c) * length_a);
    return std::atan2(above, below);
}

gp_Pnt to_pnt(const core::Point3& point) { return {point.x, point.y, point.z}; }

core::Aabb box_of(const gp_Pnt& a, const gp_Pnt& b, const gp_Pnt& c) {
    return {.min = {.x = std::min({a.X(), b.X(), c.X()}),
                    .y = std::min({a.Y(), b.Y(), c.Y()}),
                    .z = std::min({a.Z(), b.Z(), c.Z()})},
            .max = {.x = std::max({a.X(), b.X(), c.X()}),
                    .y = std::max({a.Y(), b.Y(), c.Y()}),
                    .z = std::max({a.Z(), b.Z(), c.Z()})}};
}

}  // namespace

WindingNumber::WindingNumber(const core::Mesh& mesh, std::span<const std::uint32_t> shell)
    : tree_{[&] {
          std::vector<core::Aabb> boxes;
          boxes.reserve(shell.size());
          triangles_.reserve(shell.size());
          for (const std::uint32_t number : shell) {
              const auto& [a, b, c] = mesh.triangles.at(number);
              const Corners& corners = triangles_.emplace_back(to_pnt(mesh.positions.at(a)),
                                                               to_pnt(mesh.positions.at(b)),
                                                               to_pnt(mesh.positions.at(c)));
              boxes.push_back(box_of(corners.a, corners.b, corners.c));
          }
          return BoxTree{boxes};
      }()} {
    far_.reserve(tree_.nodes().size());
    for (const BoxTree::Node& node : tree_.nodes()) {
        gp_Vec area;
        gp_XYZ weighted;
        double weight = 0.0;
        for (const std::uint32_t item : tree_.items().subspan(node.first, node.last - node.first)) {
            const auto& [a, b, c] = triangles_[item];
            constexpr double kHalf = 0.5;
            constexpr double kThird = 1.0 / 3.0;
            const gp_Vec own = gp_Vec{a, b}.Crossed(gp_Vec{a, c}) * kHalf;
            area += own;
            weighted += (a.XYZ() + b.XYZ() + c.XYZ()) * (kThird * own.Magnitude());
            weight += own.Magnitude();
        }
        const gp_Pnt least{node.box.min.x, node.box.min.y, node.box.min.z};
        const gp_Pnt most{node.box.max.x, node.box.max.y, node.box.max.z};
        const gp_Pnt middle = weight > 0.0 ? gp_Pnt{weighted / weight} : least;
        const gp_Vec reach{std::max(middle.X() - least.X(), most.X() - middle.X()),
                           std::max(middle.Y() - least.Y(), most.Y() - middle.Y()),
                           std::max(middle.Z() - least.Z(), most.Z() - middle.Z())};
        far_.push_back({.middle = middle, .area = area, .radius = reach.Magnitude()});
    }
}

double WindingNumber::at(const gp_Pnt& eye) const {
    // How many times a node's size away it is taken as one flat.
    constexpr double kAfar = 3.0;
    double halves = 0.0;
    const std::span<const BoxTree::Node> nodes = tree_.nodes();
    for (std::size_t index = 0; index < nodes.size();) {
        const Far& far = far_[index];
        const gp_Vec to_middle{eye, far.middle};
        const double away = to_middle.Magnitude();
        if (away > kAfar * far.radius) {
            constexpr double kHalf = 0.5;
            halves += kHalf * far.area.Dot(to_middle) / (away * away * away);
            index = nodes[index].after;
            continue;
        }
        if (tree_.is_leaf(index)) {
            for (const std::uint32_t item : tree_.items().subspan(
                     nodes[index].first, nodes[index].last - nodes[index].first)) {
                const auto& [a, b, c] = triangles_[item];
                halves += half_solid_angle(a, b, c, eye);
            }
        }
        ++index;
    }
    // Over the whole sphere's solid angle, 4 pi, halved as they are.
    constexpr double kHalfSphere = 2.0 * std::numbers::pi;
    return halves / kHalfSphere;
}

}  // namespace lilivy::geometry::detail
