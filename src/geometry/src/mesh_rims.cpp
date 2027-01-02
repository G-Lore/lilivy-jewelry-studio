// SPDX-License-Identifier: GPL-3.0-or-later
#include "mesh_rims.hpp"

#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

#include "box_tree.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/tolerance.hpp"

namespace lilivy::geometry::detail {

namespace {

/// An open edge, in space.
struct Rim {
    gp_Pnt from;
    gp_Pnt to;
};

/// How near two edges must run to be one line: twice the tolerance, since a
/// corner sewn to another may move by as much.
constexpr double kNear = 2.0 * kModelingTolerance.value();

/// The distance from `point` to the edge `rim`.
double distance(const gp_Pnt& point, const Rim& rim) {
    const gp_Vec along{rim.from, rim.to};
    const double part =
        std::clamp(gp_Vec{rim.from, point}.Dot(along) / along.SquareMagnitude(), 0.0, 1.0);
    return point.Distance(rim.from.Translated(along * part));
}

/// Whether `other` runs along `rim` from its start on, over some length.
bool runs_along(const Rim& other, const Rim& rim) {
    if (distance(rim.from, other) > kNear) {
        return false;
    }
    const gp_Vec along{rim.from, rim.to};
    const double length = along.Magnitude();
    const gp_Vec way = along / length;
    const double shared = std::min(length, std::max(gp_Vec{rim.from, other.from}.Dot(way),
                                                    gp_Vec{rim.from, other.to}.Dot(way)));
    return shared > kNear && distance(rim.from.Translated(way * shared), other) <= kNear;
}

}  // namespace

std::size_t most_along_a_line(const core::Mesh& mesh, std::size_t enough,
                              const Interrupt& interrupt) {
    std::vector<Rim> rims;
    const std::vector<core::MeshEdge> edges = core::boundary_edges(mesh);
    rims.reserve(edges.size());
    std::ranges::transform(edges, std::back_inserter(rims), [&mesh](const core::MeshEdge& edge) {
        const core::Point3& from = mesh.positions.at(edge[0]);
        const core::Point3& to = mesh.positions.at(edge[1]);
        return Rim{.from = {from.x, from.y, from.z}, .to = {to.x, to.y, to.z}};
    });
    std::vector<core::Aabb> boxes;
    boxes.reserve(rims.size());
    std::ranges::transform(rims, std::back_inserter(boxes), [](const Rim& rim) {
        return core::Aabb{.min = {.x = std::min(rim.from.X(), rim.to.X()),
                                  .y = std::min(rim.from.Y(), rim.to.Y()),
                                  .z = std::min(rim.from.Z(), rim.to.Z())},
                          .max = {.x = std::max(rim.from.X(), rim.to.X()),
                                  .y = std::max(rim.from.Y(), rim.to.Y()),
                                  .z = std::max(rim.from.Z(), rim.to.Z())}};
    });
    const BoxTree tree{boxes};
    std::size_t most = rims.empty() ? 0 : 1;
    // The stretch that edges share starts where the last of them does, so to
    // look from each end of each edge finds every one.
    for (std::uint32_t index = 0; index < rims.size(); ++index) {
        for (const Rim& rim : {rims[index], Rim{.from = rims[index].to, .to = rims[index].from}}) {
            if (most >= enough || interrupt.stopped()) {
                return std::min(most, enough);
            }
            const core::Aabb start{.min = {.x = rim.from.X() - kNear,
                                           .y = rim.from.Y() - kNear,
                                           .z = rim.from.Z() - kNear},
                                   .max = {.x = rim.from.X() + kNear,
                                           .y = rim.from.Y() + kNear,
                                           .z = rim.from.Z() + kNear}};
            std::size_t along = 1;
            tree.near(start, [&](std::uint32_t other) {
                along += other != index && runs_along(rims[other], rim) ? 1U : 0U;
            });
            most = std::max(most, along);
        }
    }
    return std::min(most, enough);
}

}  // namespace lilivy::geometry::detail
