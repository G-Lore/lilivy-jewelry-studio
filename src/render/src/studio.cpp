// SPDX-License-Identifier: GPL-3.0-or-later
#include "studio.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <optional>
#include <span>

#include "lilivy/core/mesh.hpp"
#include "lilivy/render/optics.hpp"
#include "lilivy/render/scene.hpp"

namespace lilivy::render::detail {

namespace {

constexpr LinearRgb kWhite{.r = 1.0, .g = 1.0, .b = 1.0};

/// A light in units of the design's radius, placed from its centre, at which
/// it points: +X to the right, −Y toward the front, +Z up.
struct RigLight {
    core::Vector3 from_centre;
    double width;
    double height;
    double radiance;
    LinearRgb colour;
};

struct RigTable {
    std::span<const RigLight> lights;
    LinearRgb surroundings;
    LinearRgb background;
    LinearRgb floor;
    double floor_roughness;
};

// The softboxes the renders of ADR028 were made and accepted with.
constexpr std::array kWhiteLights{
    RigLight{.from_centre = {.x = -2.8, .y = -2.2, .z = 3.6},
             .width = 2.5,
             .height = 2.5,
             .radiance = 6.0,
             .colour = kWhite},
    RigLight{.from_centre = {.x = 3.4, .y = 1.5, .z = 2.7},
             .width = 1.55,
             .height = 3.7,
             .radiance = 5.0,
             .colour = kWhite},
};

constexpr std::array kDarkLights{
    RigLight{.from_centre = {.x = -3.0, .y = -1.2, .z = 2.4},
             .width = 1.0,
             .height = 4.0,
             .radiance = 13.0,
             .colour = kWhite},
    RigLight{.from_centre = {.x = 3.0, .y = -0.4, .z = 2.2},
             .width = 1.0,
             .height = 4.0,
             .radiance = 9.0,
             .colour = kWhite},
    RigLight{.from_centre = {.x = 0.0, .y = 1.6, .z = 4.2},
             .width = 3.0,
             .height = 1.2,
             .radiance = 8.0,
             .colour = kWhite},
};

constexpr std::array kDaylightLights{
    RigLight{.from_centre = {.x = -4.2, .y = -1.8, .z = 2.4},
             .width = 3.4,
             .height = 3.4,
             .radiance = 7.0,
             .colour = {.r = 1.0, .g = 0.90, .b = 0.76}},
};

constexpr RigTable kWhiteStudio{.lights = kWhiteLights,
                                .surroundings = {.r = 0.25, .g = 0.25, .b = 0.25},
                                .background = {.r = 0.90, .g = 0.90, .b = 0.90},
                                .floor = {.r = 0.80, .g = 0.80, .b = 0.80},
                                .floor_roughness = 0.35};

constexpr RigTable kDarkStudio{.lights = kDarkLights,
                               .surroundings = {.r = 0.07, .g = 0.07, .b = 0.07},
                               .background = {.r = 0.015, .g = 0.015, .b = 0.015},
                               .floor = {.r = 0.02, .g = 0.02, .b = 0.02},
                               .floor_roughness = 0.25};

constexpr RigTable kSoftDaylight{.lights = kDaylightLights,
                                 .surroundings = {.r = 0.32, .g = 0.38, .b = 0.47},
                                 .background = {.r = 0.72, .g = 0.78, .b = 0.86},
                                 .floor = {.r = 0.80, .g = 0.79, .b = 0.77},
                                 .floor_roughness = 0.6};

constexpr const RigTable& table_of(Rig rig) noexcept {
    switch (rig) {
        case Rig::WhiteStudio:
            return kWhiteStudio;
        case Rig::DarkStudio:
            return kDarkStudio;
        case Rig::SoftDaylight:
            return kSoftDaylight;
    }
    return kWhiteStudio;
}

/// The floor is whole out to this many radii of the design from its centre,
/// and gone at `kStudioReach`.
constexpr double kFloorSolid = 1.5;

/// The floor lies this far under the design, in radii: touching it, the two
/// surfaces would be drawn through each other.
constexpr double kFloorGap = 0.002;

}  // namespace

double radius_of(const core::Aabb& bounds) noexcept {
    return std::hypot(bounds.max.x - bounds.min.x, bounds.max.y - bounds.min.y,
                      bounds.max.z - bounds.min.z) /
           2;
}

core::Point3 centre_of(const core::Aabb& bounds) noexcept {
    return {.x = (bounds.min.x + bounds.max.x) / 2,
            .y = (bounds.min.y + bounds.max.y) / 2,
            .z = (bounds.min.z + bounds.max.z) / 2};
}

Studio studio_for(Rig rig, Backdrop backdrop, const core::Aabb& bounds) {
    const RigTable& table = table_of(rig);
    const double radius = radius_of(bounds);
    const core::Point3 centre = centre_of(bounds);

    Studio studio{.lights = {},
                  .surroundings = table.surroundings,
                  .background = table.background,
                  .floor = std::nullopt};
    studio.lights.reserve(table.lights.size());
    std::ranges::transform(
        table.lights, std::back_inserter(studio.lights), [&centre, radius](const RigLight& light) {
            return Light{.position = {.x = centre.x + (light.from_centre.x * radius),
                                      .y = centre.y + (light.from_centre.y * radius),
                                      .z = centre.z + (light.from_centre.z * radius)},
                         .target = centre,
                         .width = light.width * radius,
                         .height = light.height * radius,
                         .radiance = light.radiance,
                         .colour = light.colour};
        });
    if (backdrop == Backdrop::SeamlessFloor) {
        studio.floor = Floor{
            .centre = {.x = centre.x, .y = centre.y, .z = bounds.min.z - (kFloorGap * radius)},
            .solid_radius = kFloorSolid * radius,
            .outer_radius = kStudioReach * radius,
            .colour = table.floor,
            .roughness = table.floor_roughness};
    }
    return studio;
}

}  // namespace lilivy::render::detail
