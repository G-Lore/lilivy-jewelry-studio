// SPDX-License-Identifier: GPL-3.0-or-later
#include "manifold_mesh.hpp"

#include <manifold/common.h>
#include <manifold/manifold.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/tolerance.hpp"

namespace lilivy::geometry::detail {

namespace {

using manifold::Manifold;

/// Why Manifold refused a shell, completing a sentence whose subject is it.
core::Message refusal(Manifold::Error error) {
    if (error == Manifold::Error::NotManifold) {
        return core::phrase("Message", "is not closed, or does not wind one way");
    }
    if (error == Manifold::Error::NonFiniteVertex) {
        return core::phrase("Message", "has a corner that is not finite");
    }
    if (error == Manifold::Error::VertexOutOfBounds) {
        return core::phrase("Message", "names a corner it does not have");
    }
    return core::Message{core::marked("Message", "could not be checked (Manifold error %1)"),
                         std::to_underlying(error)};
}

std::unexpected<GeometryError> cancelled() {
    return fail(GeometryErrorKind::Cancelled,
                core::marked("Message", "the union of the shells was cancelled"));
}

/// The Manifolds of some bodies, each made the first time it is asked for.
class LazySolids {
public:
    explicit LazySolids(std::span<const core::Mesh> bodies)
        : bodies_{bodies}, solids_(bodies.size()) {}

    /// The Manifold of body `index`, which must be one of the bodies.
    std::expected<Manifold, GeometryError> at(std::size_t index) {
        std::optional<Manifold>& solid = solids_.at(index);
        if (!solid.has_value()) {
            auto made = to_manifold(bodies_[index]);
            if (!made) {
                return std::unexpected{std::move(made).error()};
            }
            solid = std::move(*made);
        }
        return *solid;
    }

private:
    std::span<const core::Mesh> bodies_;
    std::vector<std::optional<Manifold>> solids_;
};

/// Whether `one` and `other` are apart by more than the tolerance.
bool apart(const core::Aabb& one, const core::Aabb& other) {
    const double gap = kModelingTolerance.value();
    return one.max.x + gap < other.min.x || other.max.x + gap < one.min.x ||
           one.max.y + gap < other.min.y || other.max.y + gap < one.min.y ||
           one.max.z + gap < other.min.z || other.max.z + gap < one.min.z;
}

/// The index among `boxes`, those of `others`, that a piece whose box is
/// `piece` came from: the boxes are apart, and the piece is inside one.
std::size_t origin_of(const manifold::Box& piece, const std::vector<std::size_t>& others,
                      std::span<const core::Aabb> boxes) {
    const manifold::vec3 middle = piece.Center();
    const auto outside = [&middle](const core::Aabb& box) {
        return std::max({box.min.x - middle.x, middle.x - box.max.x, box.min.y - middle.y,
                         middle.y - box.max.y, box.min.z - middle.z, middle.z - box.max.z});
    };
    return static_cast<std::size_t>(std::ranges::distance(
        others.begin(), std::ranges::min_element(
                            others, {}, [&](std::size_t index) { return outside(boxes[index]); })));
}

/// Puts in `volumes` the volume `batch`'s body shares with each of the others.
std::expected<void, GeometryError> share(LazySolids& solids, const Batch& batch,
                                         std::span<const core::Aabb> boxes,
                                         std::vector<double>& volumes) {
    auto body = solids.at(batch.body);
    if (!body) {
        return std::unexpected{std::move(body).error()};
    }
    std::vector<Manifold> others;
    others.reserve(batch.others.size());
    for (const std::size_t index : batch.others) {
        auto other = solids.at(index);
        if (!other) {
            return std::unexpected{std::move(other).error()};
        }
        others.push_back(*std::move(other));
    }
    // Apart, the others are one solid of many pieces, and no piece of what
    // they share with the body is in two of them.
    const Manifold shared = *body ^ Manifold::BatchBoolean(others, manifold::OpType::Add);
    if (shared.Status() != Manifold::Error::NoError) {
        return fail(GeometryErrorKind::KernelFailure,
                    core::marked("Message", "the mesh library failed (%1)"),
                    refusal(shared.Status()));
    }
    if (batch.others.size() == 1) {
        volumes[batch.places.front()] = shared.Volume();
        return {};
    }
    for (const Manifold& piece : shared.Decompose()) {
        volumes[batch.places[origin_of(piece.BoundingBox(), batch.others, boxes)]] +=
            piece.Volume();
    }
    return {};
}

}  // namespace

std::vector<Batch> batches_of(std::span<const std::array<std::size_t, 2>> pairs,
                              std::span<const core::Aabb> boxes) {
    std::vector<std::size_t> met(boxes.size(), 0);
    for (const auto& [one, other] : pairs) {
        ++met[one];
        ++met[other];
    }
    std::vector<Batch> batches;
    std::vector<std::vector<std::size_t>> batches_at(boxes.size());
    for (std::size_t place = 0; place < pairs.size(); ++place) {
        const auto& [one, other] = pairs[place];
        const bool first = met[one] >= met[other];
        const std::size_t body = first ? one : other;
        const std::size_t partner = first ? other : one;
        std::vector<std::size_t>& own = batches_at[body];
        const auto room = std::ranges::find_if(own, [&](std::size_t index) {
            return std::ranges::all_of(batches[index].others, [&](std::size_t there) {
                return apart(boxes[there], boxes[partner]);
            });
        });
        if (room == own.end()) {
            own.push_back(batches.size());
            batches.push_back({.body = body, .others = {partner}, .places = {place}});
            continue;
        }
        batches[*room].others.push_back(partner);
        batches[*room].places.push_back(place);
    }
    return batches;
}

std::expected<Manifold, GeometryError> to_manifold(const core::Mesh& shell) noexcept {
    return guarded([&]() -> std::expected<Manifold, GeometryError> {
        manifold::MeshGL64 mesh;
        mesh.numProp = 3;
        mesh.tolerance = kModelingTolerance.value();
        mesh.vertProperties.reserve(shell.positions.size() * 3);
        for (const core::Point3& point : shell.positions) {
            mesh.vertProperties.insert(mesh.vertProperties.end(), {point.x, point.y, point.z});
        }
        mesh.triVerts.reserve(shell.triangles.size() * 3);
        for (const auto& [a, b, c] : shell.triangles) {
            mesh.triVerts.insert(mesh.triVerts.end(), {a, b, c});
        }
        Manifold solid{mesh};
        if (const Manifold::Error status = solid.Status(); status != Manifold::Error::NoError) {
            return fail(GeometryErrorKind::InvalidArgument, refusal(status));
        }
        return solid;
    });
}

std::expected<core::Mesh, GeometryError> from_manifold(const Manifold& solid) noexcept {
    return guarded([&]() -> std::expected<core::Mesh, GeometryError> {
        if (solid.Status() != Manifold::Error::NoError) {
            return fail(GeometryErrorKind::KernelFailure,
                        core::marked("Message", "the mesh library failed (%1)"),
                        refusal(solid.Status()));
        }
        const manifold::MeshGL64 mesh = solid.GetMeshGL64();
        const std::size_t stride = mesh.numProp;
        if (stride < 3 || mesh.vertProperties.size() % stride != 0 ||
            mesh.vertProperties.size() / stride > std::numeric_limits<std::uint32_t>::max()) {
            return fail(
                GeometryErrorKind::KernelFailure,
                core::marked("Message", "the mesh library gave positions that cannot be read"));
        }
        core::Mesh made;
        const std::span<const double> properties{mesh.vertProperties};
        made.positions.reserve(properties.size() / stride);
        for (std::size_t at = 0; at < properties.size(); at += stride) {
            made.positions.push_back(core::Point3{
                .x = properties[at], .y = properties[at + 1], .z = properties[at + 2]});
        }
        const std::span<const std::uint64_t> corners{mesh.triVerts};
        made.triangles.reserve(corners.size() / 3);
        for (std::size_t at = 0; at + 2 < corners.size(); at += 3) {
            const std::array<std::uint64_t, 3> triangle{corners[at], corners[at + 1],
                                                        corners[at + 2]};
            const std::size_t count = made.positions.size();
            if (std::ranges::any_of(triangle,
                                    [count](std::uint64_t corner) { return corner >= count; })) {
                return fail(GeometryErrorKind::KernelFailure,
                            core::marked("Message",
                                         "the mesh library gave a triangle with no such corner"));
            }
            made.triangles.push_back({static_cast<std::uint32_t>(triangle[0]),
                                      static_cast<std::uint32_t>(triangle[1]),
                                      static_cast<std::uint32_t>(triangle[2])});
        }
        return made;
    });
}

std::expected<core::Mesh, GeometryError> unite(std::span<const core::Mesh> bodies,
                                               const Interrupt& interrupt) noexcept {
    return guarded([&]() -> std::expected<core::Mesh, GeometryError> {
        std::vector<Manifold> solids;
        solids.reserve(bodies.size());
        for (const core::Mesh& body : bodies) {
            if (interrupt.stopped()) {
                return cancelled();
            }
            auto solid = to_manifold(body);
            if (!solid) {
                return std::unexpected{std::move(solid).error()};
            }
            solids.push_back(std::move(*solid));
        }
        if (interrupt.stopped()) {
            return cancelled();
        }
        return from_manifold(Manifold::BatchBoolean(solids, manifold::OpType::Add));
    });
}

std::expected<std::vector<double>, GeometryError> shared_volumes(
    std::span<const core::Mesh> bodies, std::span<const std::array<std::size_t, 2>> pairs,
    const Interrupt& interrupt) noexcept {
    return guarded([&]() -> std::expected<std::vector<double>, GeometryError> {
        for (const auto& [one, other] : pairs) {
            if (one >= bodies.size() || other >= bodies.size()) {
                return fail(GeometryErrorKind::InvalidArgument,
                            core::marked("Message", "a pair names a body that is not there"));
            }
        }
        LazySolids solids{bodies};
        std::vector<core::Aabb> boxes;
        boxes.reserve(bodies.size());
        std::ranges::transform(bodies, std::back_inserter(boxes), [](const core::Mesh& body) {
            return core::bounds(body).value_or(core::Aabb{});
        });
        std::vector<double> volumes(pairs.size(), 0.0);
        for (const Batch& batch : batches_of(pairs, boxes)) {
            if (interrupt.stopped()) {
                return cancelled();
            }
            if (auto measured = share(solids, batch, boxes, volumes); !measured) {
                return std::unexpected{std::move(measured).error()};
            }
        }
        return volumes;
    });
}

}  // namespace lilivy::geometry::detail
