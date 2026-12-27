// SPDX-License-Identifier: GPL-3.0-or-later
#include "manifold_mesh.hpp"

#include <manifold/common.h>
#include <manifold/manifold.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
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

/// The volume bodies `one` and `other` of `solids` share.
std::expected<double, GeometryError> shared_volume(LazySolids& solids, std::size_t one,
                                                   std::size_t other) {
    auto first = solids.at(one);
    if (!first) {
        return std::unexpected{std::move(first).error()};
    }
    auto second = solids.at(other);
    if (!second) {
        return std::unexpected{std::move(second).error()};
    }
    const Manifold shared = *first ^ *second;
    if (shared.Status() != Manifold::Error::NoError) {
        return fail(GeometryErrorKind::KernelFailure,
                    core::marked("Message", "the mesh library failed (%1)"),
                    refusal(shared.Status()));
    }
    return shared.Volume();
}

}  // namespace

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
        std::vector<double> volumes;
        volumes.reserve(pairs.size());
        for (const auto& [one, other] : pairs) {
            if (interrupt.stopped()) {
                return cancelled();
            }
            auto shared = shared_volume(solids, one, other);
            if (!shared) {
                return std::unexpected{std::move(shared).error()};
            }
            volumes.push_back(*shared);
        }
        return volumes;
    });
}

}  // namespace lilivy::geometry::detail
