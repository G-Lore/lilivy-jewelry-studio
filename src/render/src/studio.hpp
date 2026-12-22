// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the render layer: the lights, floor and background of a scene,
// in millimetres, for a design of given bounds. docs/rendering.md §The studio
// says what each rig is for; every number is the project's choice.

#include <optional>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/render/optics.hpp"
#include "lilivy/render/scene.hpp"

namespace lilivy::render::detail {

/// A flat rectangle that shines toward `target`, seen in reflections and by
/// no camera. Its brightness is a radiance, so that a larger design, lit by
/// larger lights farther off, looks the same.
struct Light {
    core::Point3 position;
    core::Point3 target;
    double width;
    double height;
    double radiance;
    LinearRgb colour;
};

/// The floor: a level disc about `centre`, whole out to `solid_radius` and
/// gone at `outer_radius`, and there from above only: a camera below looks
/// through it.
struct Floor {
    core::Point3 centre;
    double solid_radius;
    double outer_radius;
    LinearRgb colour;
    double roughness;
};

struct Studio {
    std::vector<Light> lights;
    /// The light that comes from everywhere: what metal and stones see where
    /// there is nothing else.
    LinearRgb surroundings;
    /// What the camera sees where there is nothing, in place of it.
    LinearRgb background;
    std::optional<Floor> floor;
};

/// The radius of the sphere around `bounds`: what a studio is measured in.
[[nodiscard]] double radius_of(const core::Aabb& bounds) noexcept;

/// The centre of `bounds`.
[[nodiscard]] core::Point3 centre_of(const core::Aabb& bounds) noexcept;

/// `rig` and `backdrop` around a design of `bounds`.
[[nodiscard]] Studio studio_for(Rig rig, Backdrop backdrop, const core::Aabb& bounds);

/// How far from the design's centre anything of a studio lies, in radii.
inline constexpr double kStudioReach = 8.0;

}  // namespace lilivy::render::detail
