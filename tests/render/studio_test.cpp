// SPDX-License-Identifier: GPL-3.0-or-later
#include "studio.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>

#include "lilivy/core/mesh.hpp"
#include "lilivy/render/scene.hpp"

namespace lilivy::render::detail {
namespace {

constexpr core::Aabb kRing{.min = {.x = -10.0, .y = -3.0, .z = -10.0},
                           .max = {.x = 10.0, .y = 3.0, .z = 14.0}};
constexpr double kScale = 10.0;
constexpr core::Vector3 kShift{.x = 100.0, .y = -50.0, .z = 7.0};

core::Point3 moved(const core::Point3& point) {
    return {.x = (point.x * kScale) + kShift.x,
            .y = (point.y * kScale) + kShift.y,
            .z = (point.z * kScale) + kShift.z};
}

void expect_near(const core::Point3& actual, const core::Point3& expected) {
    constexpr double kTolerance = 1e-9;
    EXPECT_NEAR(actual.x, expected.x, kTolerance);
    EXPECT_NEAR(actual.y, expected.y, kTolerance);
    EXPECT_NEAR(actual.z, expected.z, kTolerance);
}

double distance(const core::Point3& a, const core::Point3& b) {
    return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
}

class StudioFor : public ::testing::TestWithParam<Rig> {};

// The same picture of a design of any size, anywhere.
TEST_P(StudioFor, FollowsTheDesignsBounds) {
    const Studio one = studio_for(GetParam(), Backdrop::SeamlessFloor, kRing);
    const Studio other = studio_for(GetParam(), Backdrop::SeamlessFloor,
                                    {.min = moved(kRing.min), .max = moved(kRing.max)});
    ASSERT_FALSE(one.lights.empty());
    ASSERT_EQ(one.lights.size(), other.lights.size());
    for (std::size_t index = 0; index < one.lights.size(); ++index) {
        SCOPED_TRACE(index);
        const Light& light = one.lights.at(index);
        const Light& larger = other.lights.at(index);
        expect_near(larger.position, moved(light.position));
        expect_near(larger.target, moved(light.target));
        EXPECT_NEAR(larger.width, light.width * kScale, 1e-9);
        EXPECT_NEAR(larger.height, light.height * kScale, 1e-9);
        EXPECT_DOUBLE_EQ(larger.radiance, light.radiance);
    }
    ASSERT_TRUE(one.floor && other.floor);
    expect_near(other.floor->centre, moved(one.floor->centre));
    EXPECT_NEAR(other.floor->solid_radius, one.floor->solid_radius * kScale, 1e-9);
    EXPECT_NEAR(other.floor->outer_radius, one.floor->outer_radius * kScale, 1e-9);
}

// No part of a light reaches into the design or under its floor, and all of
// it is within the reach the cameras' clip planes are set by.
TEST_P(StudioFor, KeepsItsLightsAroundTheDesign) {
    const double radius = radius_of(kRing);
    const core::Point3 centre = centre_of(kRing);
    for (const Light& light : studio_for(GetParam(), Backdrop::SeamlessFloor, kRing).lights) {
        expect_near(light.target, centre);
        const double half_diagonal = std::hypot(light.width, light.height) / 2;
        const double away = distance(light.position, centre);
        EXPECT_GT(away, radius);  // It faces the centre, so no corner is nearer.
        EXPECT_GT(light.position.z - half_diagonal, kRing.min.z);
        EXPECT_LT(std::hypot(away, half_diagonal), kStudioReach * radius);
        EXPECT_GT(light.radiance, 0.0);
    }
}

TEST_P(StudioFor, LaysTheFloorJustUnderTheDesign) {
    const Studio studio = studio_for(GetParam(), Backdrop::SeamlessFloor, kRing);
    ASSERT_TRUE(studio.floor.has_value());
    EXPECT_LT(studio.floor->centre.z, kRing.min.z);
    EXPECT_GT(studio.floor->centre.z, kRing.min.z - (0.01 * radius_of(kRing)));
    EXPECT_GT(studio.floor->solid_radius, radius_of(kRing));
    EXPECT_GT(studio.floor->outer_radius, studio.floor->solid_radius);
}

TEST_P(StudioFor, HasNoFloorBehindATransparentPicture) {
    const Studio studio = studio_for(GetParam(), Backdrop::Transparent, kRing);
    EXPECT_FALSE(studio.floor.has_value());
    EXPECT_FALSE(studio.lights.empty());
}

INSTANTIATE_TEST_SUITE_P(EveryRig, StudioFor,
                         ::testing::Values(Rig::WhiteStudio, Rig::DarkStudio, Rig::SoftDaylight));

}  // namespace
}  // namespace lilivy::render::detail
