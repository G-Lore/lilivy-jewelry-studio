// SPDX-License-Identifier: GPL-3.0-or-later
#include "mesh_winding.hpp"

#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>
#include <gp_XYZ.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "box_tree.hpp"
#include "lilivy/core/mesh.hpp"

namespace lilivy::geometry::detail {

namespace {

/// A triangle's side: the edge it is on, the triangle, and whether the
/// triangle runs along it from its lower corner to its higher.
struct Side {
    core::MeshEdge edge;
    std::uint32_t triangle = 0;
    bool up = false;
};

/// A triangle across an edge, and whether it winds as this one does.
struct Neighbour {
    std::uint32_t triangle = 0;
    bool agrees = true;
};

/// For each triangle of `mesh`, those across its three edges.
std::vector<std::vector<Neighbour>> neighbours_of(const core::Mesh& mesh) {
    std::vector<Side> sides;
    sides.reserve(mesh.triangles.size() * 3);
    for (std::uint32_t number = 0; number < mesh.triangles.size(); ++number) {
        const auto& [a, b, c] = mesh.triangles[number];
        for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}}) {
            sides.push_back({.edge = {std::min(from, to), std::max(from, to)},
                             .triangle = number,
                             .up = from < to});
        }
    }
    std::ranges::sort(sides, {},
                      [](const Side& side) { return std::pair{side.edge, side.triangle}; });
    std::vector<std::vector<Neighbour>> across(mesh.triangles.size());
    for (std::size_t at = 1; at < sides.size(); ++at) {
        const Side& one = sides[at - 1];
        const Side& other = sides[at];
        if (one.edge == other.edge) {
            const bool agrees = one.up != other.up;
            across[one.triangle].push_back({.triangle = other.triangle, .agrees = agrees});
            across[other.triangle].push_back({.triangle = one.triangle, .agrees = agrees});
        }
    }
    return across;
}

/// For each of `shell`'s triangles, by its index in the mesh, whether it must
/// be turned over to wind as the shell's first does, put in `turned`, which
/// has none of them yet. False if no turning makes the shell wind one way.
bool follow(std::span<const std::uint32_t> shell, const std::vector<std::vector<Neighbour>>& across,
            std::vector<std::optional<bool>>& turned) {
    std::vector<std::uint32_t> reached{shell.front()};
    turned[shell.front()] = false;
    for (std::size_t at = 0; at < reached.size(); ++at) {
        const std::uint32_t triangle = reached[at];
        const bool is_turned = turned[triangle].value_or(false);
        for (const Neighbour& next : across[triangle]) {
            const bool wanted = is_turned == next.agrees;
            if (!turned[next.triangle].has_value()) {
                turned[next.triangle] = wanted;
                reached.push_back(next.triangle);
            } else if (turned[next.triangle] != wanted) {
                return false;
            }
        }
    }
    return true;
}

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

std::size_t wind_one_way(core::Mesh& mesh, std::span<const std::vector<std::uint32_t>> shells) {
    const std::vector<std::vector<Neighbour>> across = neighbours_of(mesh);
    std::vector<std::optional<bool>> turned(mesh.triangles.size());
    std::size_t count = 0;
    for (const std::vector<std::uint32_t>& shell : shells) {
        if (shell.empty() || !follow(shell, across, turned)) {
            continue;
        }
        const auto against = static_cast<std::size_t>(std::ranges::count_if(
            shell, [&turned](std::uint32_t number) { return turned[number] == true; }));
        // The fewer are turned, whichever way the first one winds.
        const bool others = against > shell.size() - against;
        for (const std::uint32_t number : shell) {
            if (turned[number] != others) {
                std::swap(mesh.triangles[number][1], mesh.triangles[number][2]);
                ++count;
            }
        }
    }
    return count;
}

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
