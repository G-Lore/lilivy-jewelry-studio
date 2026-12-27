// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/render/scene.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mesh.hpp"
#include "scenes.hpp"

namespace lilivy::render {
namespace {

using core::StandardView;
using testing::gem;
using testing::kLook;
using testing::metal;
using testing::shot;

TEST(ImageSizeMake, TakesEverySideBlenderDoes) {
    const auto least = ImageSize::make(ImageSize::kMinSide, ImageSize::kMaxSide);
    ASSERT_TRUE(least.has_value());
    EXPECT_EQ(least->width(), ImageSize::kMinSide);
    EXPECT_EQ(least->height(), ImageSize::kMaxSide);
}

TEST(ImageSizeMake, RefusesASideOutOfRange) {
    using Side = std::pair<std::uint32_t, std::uint32_t>;
    for (const auto& [width, height] :
         {Side{0, 0}, Side{0, 100}, Side{100, 0}, Side{ImageSize::kMinSide - 1, 100},
          Side{100, ImageSize::kMaxSide + 1}, Side{ImageSize::kMaxSide + 1, 100}}) {
        SCOPED_TRACE(std::to_string(width) + " x " + std::to_string(height));
        const auto size = ImageSize::make(width, height);
        ASSERT_FALSE(size.has_value());
        EXPECT_EQ(size.error().kind, SceneErrorKind::InvalidArgument);
    }
}

TEST(RenderSceneMake, KeepsWhatItIsGivenAndTheBoxAroundIt) {
    const auto scene = RenderScene::make(
        {metal(), gem()}, {shot(StandardView::Front), shot(StandardView::Top)}, kLook);
    ASSERT_TRUE(scene.has_value()) << scene.error().message.text();
    EXPECT_EQ(scene->objects().size(), 2U);
    EXPECT_EQ(scene->shots().size(), 2U);
    EXPECT_EQ(scene->look().quality, Quality::Good);
    EXPECT_DOUBLE_EQ(scene->bounds().min.x, -10.0);
    EXPECT_DOUBLE_EQ(scene->bounds().min.y, -3.0);  // The gem's.
    EXPECT_DOUBLE_EQ(scene->bounds().min.z, -10.0);
    EXPECT_DOUBLE_EQ(scene->bounds().max.z, 14.0);  // The gem's.
}

/// The message `make` refuses `objects` and `shots` with; empty if it takes
/// them.
std::string refusal(std::vector<RenderObject> objects, std::vector<Shot> shots) {
    const auto scene = RenderScene::make(std::move(objects), std::move(shots), kLook);
    if (scene) {
        return {};
    }
    EXPECT_EQ(scene.error().kind, SceneErrorKind::InvalidArgument);
    return scene.error().message.text();
}

TEST(RenderSceneMake, RefusesASceneWithNothingInIt) {
    EXPECT_EQ(refusal({}, {shot(StandardView::Top)}), "there is nothing to render");
    EXPECT_EQ(refusal({metal()}, {}), "there is no view to render");
}

/// The refusal of a scene whose second object is `mesh`.
std::string refusal_of(core::Mesh mesh) {
    RenderObject bad = gem();
    bad.mesh = std::move(mesh);
    return refusal({metal(), std::move(bad)}, {shot(StandardView::Top)});
}

TEST(RenderSceneMake, RefusesAMeshThatIsNotWhole) {
    core::Mesh no_triangles = gem().mesh;
    no_triangles.triangles.clear();
    EXPECT_EQ(refusal_of(no_triangles), "object 2 has no triangles");

    // The first index past the last position, in each place of a triangle.
    for (const std::size_t place : {0U, 1U, 2U}) {
        core::Mesh bad_index = gem().mesh;
        bad_index.triangles.back().at(place) =
            static_cast<std::uint32_t>(bad_index.positions.size());
        EXPECT_EQ(refusal_of(bad_index), "object 2 has a triangle with a corner that is not there");
    }

    core::Mesh few_normals = testing::with_normals(gem().mesh);
    few_normals.normals.pop_back();
    EXPECT_EQ(refusal_of(few_normals), "object 2 has normals for some points and not for others");
}

TEST(RenderSceneMake, RefusesNumbersNoPictureCanHold) {
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    for (const double bad : {kNaN, -std::numeric_limits<double>::infinity(),
                             RenderScene::kMaxCoordinate * 1.001, 1e300}) {
        for (double core::Point3::* const axis :
             {&core::Point3::x, &core::Point3::y, &core::Point3::z}) {
            core::Mesh mesh = gem().mesh;
            mesh.positions.back().*axis = bad;
            EXPECT_EQ(refusal_of(mesh), "object 2 has a point that is too far away, or nowhere");
        }
    }
    core::Mesh bad_normal = testing::with_normals(gem().mesh);
    bad_normal.normals.front().y = std::numeric_limits<float>::quiet_NaN();
    EXPECT_EQ(refusal_of(bad_normal), "object 2 has a normal that is not a direction");
}

// A position no triangle with an area uses has a normal of zero, as
// core::Mesh documents: Blender puts one of its own there.
TEST(RenderSceneMake, TakesANormalOfZero) {
    RenderObject object = metal();
    object.mesh.normals.front() = {.x = 0.0F, .y = 0.0F, .z = 0.0F};
    EXPECT_EQ(refusal({object}, {shot(StandardView::Top)}), "");
}

TEST(RenderSceneMake, RefusesADesignWithNoSize) {
    RenderObject point = gem();
    point.mesh.positions.assign(point.mesh.positions.size(), {.x = 1.0, .y = 2.0, .z = 3.0});
    EXPECT_EQ(refusal({point}, {shot(StandardView::Top)}), "the design is too small to render");
}

TEST(RenderSceneMake, RefusesACameraThatIsNowhere) {
    Shot lost = shot(StandardView::Top);
    lost.camera.pan(std::numeric_limits<float>::max(), 0.0F);
    EXPECT_EQ(refusal({metal()}, {shot(StandardView::Top), lost}),
              "the camera of shot 2 is too far away, or nowhere");
}

}  // namespace
}  // namespace lilivy::render
