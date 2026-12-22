// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// What the render tests put in a scene: small meshes, cameras and shots.

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/render/scene.hpp"

namespace lilivy::render::testing {

/// The box from `min` to `max`, two triangles to a face, wound outward, its
/// corners shared and without normals.
inline core::Mesh box_mesh(const core::Point3& min, const core::Point3& max) {
    core::Mesh mesh;
    for (const double z : {min.z, max.z}) {
        for (const double y : {min.y, max.y}) {
            for (const double x : {min.x, max.x}) {
                mesh.positions.push_back({.x = x, .y = y, .z = z});
            }
        }
    }
    mesh.triangles = {{0, 2, 3}, {0, 3, 1}, {4, 5, 7}, {4, 7, 6}, {0, 1, 5}, {0, 5, 4},
                      {2, 6, 7}, {2, 7, 3}, {0, 4, 6}, {0, 6, 2}, {1, 3, 7}, {1, 7, 5}};
    return mesh;
}

/// `mesh` with a normal at every position, all of them up.
inline core::Mesh with_normals(core::Mesh mesh) {
    mesh.normals.assign(mesh.positions.size(), core::Vec3f{.x = 0.0F, .y = 0.0F, .z = 1.0F});
    return mesh;
}

inline RenderObject metal(core::Alloy alloy = core::Alloy::Gold18kYellow) {
    return {.mesh = with_normals(
                box_mesh({.x = -10.0, .y = -2.0, .z = -10.0}, {.x = 10.0, .y = 2.0, .z = 10.0})),
            .surface = MetalSurface{alloy}};
}

inline RenderObject gem(core::GemMaterial material = core::GemMaterial::Ruby) {
    return {.mesh = box_mesh({.x = -3.0, .y = -3.0, .z = 10.0}, {.x = 3.0, .y = 3.0, .z = 14.0}),
            .surface = GemSurface{material}};
}

/// A shot of `view`, fitted to the box of `metal()` and `gem()`.
inline Shot shot(core::StandardView view, std::uint32_t width = 300, std::uint32_t height = 200,
                 std::optional<core::Alloy> alloy = std::nullopt) {
    core::Camera camera = core::Camera::standard(view);
    camera.fit(
        {.min = {.x = -10.0, .y = -3.0, .z = -10.0}, .max = {.x = 10.0, .y = 3.0, .z = 14.0}},
        static_cast<float>(width) / static_cast<float>(height));
    return {.camera = camera, .size = ImageSize::make(width, height).value(), .metal = alloy};
}

inline constexpr Look kLook{.finish = Finish::Polished,
                            .rig = Rig::WhiteStudio,
                            .backdrop = Backdrop::SeamlessFloor,
                            .quality = Quality::Good};

}  // namespace lilivy::render::testing
