// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/render/scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <utility>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/vec.hpp"
#include "studio.hpp"

namespace lilivy::render {

namespace {

/// The refusal that says `text`, a marked one, with `values` in its places.
template <typename... Values>
std::unexpected<SceneError> refuse(core::TextFor<sizeof...(Values)> text, const Values&... values) {
    return std::unexpected{SceneError{.kind = SceneErrorKind::InvalidArgument,
                                      .message = core::Message{text, values...}}};
}

/// Whether every coordinate of `point` is a number within the scene's reach.
bool within_reach(const core::Point3& point) noexcept {
    // A NaN compares false, so it fails here too.
    return std::abs(point.x) <= RenderScene::kMaxCoordinate &&
           std::abs(point.y) <= RenderScene::kMaxCoordinate &&
           std::abs(point.z) <= RenderScene::kMaxCoordinate;
}

bool within_reach(core::Vec3 point) noexcept {
    return within_reach(core::Point3{.x = static_cast<double>(point.x),
                                     .y = static_cast<double>(point.y),
                                     .z = static_cast<double>(point.z)});
}

/// What is wrong with `mesh`, or nothing.
std::optional<core::TextFor<0>> fault_of(const core::Mesh& mesh) noexcept {
    if (mesh.triangles.empty()) {
        return core::phrase("Message", "has no triangles");
    }
    const std::size_t count = mesh.positions.size();
    const bool corners = std::ranges::all_of(mesh.triangles, [count](const auto& triangle) {
        return std::ranges::all_of(triangle,
                                   [count](std::uint32_t corner) { return corner < count; });
    });
    if (!corners) {
        return core::phrase("Message", "has a triangle with a corner that is not there");
    }
    if (!std::ranges::all_of(mesh.positions,
                             [](const core::Point3& point) { return within_reach(point); })) {
        return core::phrase("Message", "has a point that is too far away, or nowhere");
    }
    if (!mesh.normals.empty() && mesh.normals.size() != count) {
        return core::phrase("Message", "has normals for some points and not for others");
    }
    if (!std::ranges::all_of(mesh.normals, [](const core::Vec3f& normal) {
            return std::isfinite(normal.x) && std::isfinite(normal.y) && std::isfinite(normal.z);
        })) {
        return core::phrase("Message", "has a normal that is not a direction");
    }
    return std::nullopt;
}

core::Aabb around(const core::Aabb& a, const core::Aabb& b) noexcept {
    return {.min = {.x = std::min(a.min.x, b.min.x),
                    .y = std::min(a.min.y, b.min.y),
                    .z = std::min(a.min.z, b.min.z)},
            .max = {.x = std::max(a.max.x, b.max.x),
                    .y = std::max(a.max.y, b.max.y),
                    .z = std::max(a.max.z, b.max.z)}};
}

/// The least radius of a design, a micrometre: a mesh smaller than that is no
/// piece of jewellery, but one that has collapsed to a point.
constexpr double kMinRadius = 1e-3;

}  // namespace

std::expected<ImageSize, SceneError> ImageSize::make(std::uint32_t width, std::uint32_t height) {
    if (std::min(width, height) < kMinSide || std::max(width, height) > kMaxSide) {
        return refuse(
            core::marked("Message", "a picture's sides must be from %1 to %2 pixels, not %3 x %4"),
            kMinSide, kMaxSide, width, height);
    }
    return ImageSize{width, height};
}

RenderScene::RenderScene(std::vector<RenderObject> objects, std::vector<Shot> shots, Look look,
                         const core::Aabb& bounds) noexcept
    : objects_{std::move(objects)}, shots_{std::move(shots)}, look_{look}, bounds_{bounds} {}

std::expected<RenderScene, SceneError> RenderScene::make(std::vector<RenderObject> objects,
                                                         std::vector<Shot> shots, Look look) {
    std::optional<core::Aabb> around_all;
    for (std::size_t index = 0; index < objects.size(); ++index) {
        const core::Mesh& mesh = objects.at(index).mesh;
        if (const auto fault = fault_of(mesh)) {
            return refuse(core::marked("Message", "object %1 %2"), index + 1, *fault);
        }
        if (const auto box = core::bounds(mesh)) {
            around_all = around_all ? around(*around_all, *box) : *box;
        }
    }
    if (!around_all) {
        return refuse(core::marked("Message", "there is nothing to render"));
    }
    if (detail::radius_of(*around_all) < kMinRadius) {
        return refuse(core::marked("Message", "the design is too small to render"));
    }
    if (shots.empty()) {
        return refuse(core::marked("Message", "there is no view to render"));
    }
    const auto lost = std::ranges::find_if(shots, [](const Shot& shot) {
        const core::Vec3 eye = shot.camera.eye();
        const core::Vec3 target = shot.camera.target();
        return !within_reach(eye) || !within_reach(target);
    });
    if (lost != shots.end()) {
        return refuse(core::marked("Message", "the camera of shot %1 is too far away, or nowhere"),
                      std::ranges::distance(shots.begin(), lost) + 1);
    }
    return RenderScene{std::move(objects), std::move(shots), look, *around_all};
}

}  // namespace lilivy::render
