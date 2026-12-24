// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/camera.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <limits>
#include <numbers>

#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/vec.hpp"

namespace lilivy::core {
namespace {

constexpr float kTolerance = 1e-4F;

// Where `point` lands in normalised device coordinates.
Vec3 to_ndc(const Camera& camera, Vec3 point, float aspect = 1.0F) {
    return transform_point(camera.projection(aspect) * camera.view(), point);
}

constexpr Vec3 kOrigin{.x = 0.0F, .y = 0.0F, .z = 0.0F};
constexpr Vec3 kUnitX{.x = 1.0F, .y = 0.0F, .z = 0.0F};
constexpr Vec3 kUnitY{.x = 0.0F, .y = 1.0F, .z = 0.0F};
constexpr Vec3 kUnitZ{.x = 0.0F, .y = 0.0F, .z = 1.0F};

// Each orthographic view puts two world axes on the screen, right and up,
// and the third along the line of sight: OpenGL's depth grows away from the
// eye, so an axis pointing at the camera comes out nearer than the origin.
TEST(CameraStandardViews, TopShowsXRightYUpAndZTowardTheEye) {
    const Camera camera = Camera::standard(StandardView::Top);
    EXPECT_FALSE(camera.is_perspective());
    EXPECT_GT(to_ndc(camera, kUnitX).x, kTolerance);
    EXPECT_NEAR(to_ndc(camera, kUnitX).y, 0.0F, kTolerance);
    EXPECT_GT(to_ndc(camera, kUnitY).y, kTolerance);
    EXPECT_NEAR(to_ndc(camera, kUnitY).x, 0.0F, kTolerance);
    EXPECT_LT(to_ndc(camera, kUnitZ).z, to_ndc(camera, kOrigin).z);
}

TEST(CameraStandardViews, FrontShowsXRightZUpAndYAway) {
    const Camera camera = Camera::standard(StandardView::Front);
    EXPECT_FALSE(camera.is_perspective());
    EXPECT_GT(to_ndc(camera, kUnitX).x, kTolerance);
    EXPECT_NEAR(to_ndc(camera, kUnitX).y, 0.0F, kTolerance);
    EXPECT_GT(to_ndc(camera, kUnitZ).y, kTolerance);
    EXPECT_NEAR(to_ndc(camera, kUnitZ).x, 0.0F, kTolerance);
    EXPECT_GT(to_ndc(camera, kUnitY).z, to_ndc(camera, kOrigin).z);
}

TEST(CameraStandardViews, RightShowsYRightZUpAndXTowardTheEye) {
    const Camera camera = Camera::standard(StandardView::Right);
    EXPECT_FALSE(camera.is_perspective());
    EXPECT_GT(to_ndc(camera, kUnitY).x, kTolerance);
    EXPECT_NEAR(to_ndc(camera, kUnitY).y, 0.0F, kTolerance);
    EXPECT_GT(to_ndc(camera, kUnitZ).y, kTolerance);
    EXPECT_NEAR(to_ndc(camera, kUnitZ).x, 0.0F, kTolerance);
    EXPECT_LT(to_ndc(camera, kUnitX).z, to_ndc(camera, kOrigin).z);
}

// The perspective view looks from the front, right and above: +X and −Y lie
// toward the eye, +Z goes up the screen, and +X is to the right of +Y.
TEST(CameraStandardViews, PerspectiveLooksFromFrontRightAndAbove) {
    const Camera camera = Camera::standard(StandardView::Perspective);
    EXPECT_TRUE(camera.is_perspective());
    EXPECT_GT(camera.eye().x, 0.0F);
    EXPECT_LT(camera.eye().y, 0.0F);
    EXPECT_GT(camera.eye().z, 0.0F);
    EXPECT_GT(to_ndc(camera, kUnitZ).y, kTolerance);
    EXPECT_GT(to_ndc(camera, kUnitX).x, to_ndc(camera, kUnitY).x);
}

// The directions the camera is made of, for whoever draws by it elsewhere.
TEST(CameraAxes, SightAndUpAreSquareAndPointWhereTheViewDoes) {
    for (const StandardView view :
         {StandardView::Top, StandardView::Front, StandardView::Right, StandardView::Perspective}) {
        const Camera camera = Camera::standard(view);
        const Vec3 forward = camera.forward();
        const Vec3 up = camera.up();
        EXPECT_NEAR(length(forward), 1.0F, kTolerance);
        EXPECT_NEAR(length(up), 1.0F, kTolerance);
        EXPECT_NEAR(dot(forward, up), 0.0F, kTolerance);
        const Vec3 reached = camera.eye() + (forward * camera.distance());
        EXPECT_NEAR(length(reached - camera.target()), 0.0F, kTolerance);
        const Vec3 above = to_ndc(camera, camera.target() + up);
        EXPECT_NEAR(above.x, 0.0F, kTolerance);
        EXPECT_GT(above.y, kTolerance);
    }
}

// The eight corners of `box`.
std::array<Vec3, 8> corners(const Aabb& box) {
    std::array<Vec3, 8> result{};
    std::size_t index = 0;
    for (const double x : {box.min.x, box.max.x}) {
        for (const double y : {box.min.y, box.max.y}) {
            for (const double z : {box.min.z, box.max.z}) {
                result.at(index++) = {.x = static_cast<float>(x),
                                      .y = static_cast<float>(y),
                                      .z = static_cast<float>(z)};
            }
        }
    }
    return result;
}

// Off the origin and longer on one axis, so that a fit that ignores the
// centre, or the aspect of a tall or a wide viewport, leaves a corner out.
constexpr Aabb kBox{.min = {.x = 5.0, .y = -3.0, .z = 2.0},
                    .max = {.x = 45.0, .y = 7.0, .z = 12.0}};

TEST(CameraFit, EveryCornerProjectsInsideTheViewport) {
    for (const StandardView view :
         {StandardView::Top, StandardView::Front, StandardView::Right, StandardView::Perspective}) {
        for (const float aspect : {0.25F, 1.0F, 4.0F}) {
            Camera camera = Camera::standard(view);
            camera.fit(kBox, aspect);
            for (const Vec3 corner : corners(kBox)) {
                const Vec3 ndc = to_ndc(camera, corner, aspect);
                SCOPED_TRACE(testing::Message()
                             << "view " << static_cast<int>(view) << ", aspect " << aspect);
                EXPECT_LE(std::abs(ndc.x), 1.0F);
                EXPECT_LE(std::abs(ndc.y), 1.0F);
                EXPECT_LE(std::abs(ndc.z), 1.0F);
            }
        }
    }
}

TEST(CameraFit, AimsAtTheCentreAndKeepsTheHeading) {
    Camera camera = Camera::standard(StandardView::Perspective);
    const float yaw = camera.yaw();
    const float pitch = camera.pitch();
    camera.fit(kBox, 1.0F);
    EXPECT_NEAR(camera.target().x, 25.0F, kTolerance);
    EXPECT_NEAR(camera.target().y, 2.0F, kTolerance);
    EXPECT_NEAR(camera.target().z, 7.0F, kTolerance);
    EXPECT_FLOAT_EQ(camera.yaw(), yaw);
    EXPECT_FLOAT_EQ(camera.pitch(), pitch);
}

// A scene that grows without a new fit stays inside the clip planes, along
// the line of sight, in every view; the camera does not move.
TEST(CameraHold, KeepsALargerSceneInsideTheClipPlanes) {
    constexpr Aabb kLarge{.min = {.x = -500.0, .y = -500.0, .z = -500.0},
                          .max = {.x = 500.0, .y = 500.0, .z = 500.0}};
    for (const StandardView view :
         {StandardView::Top, StandardView::Front, StandardView::Right, StandardView::Perspective}) {
        Camera camera = Camera::standard(view);
        camera.fit(kBox, 1.0F);
        const Vec3 target = camera.target();
        const float distance = camera.distance();
        camera.hold(kLarge);
        EXPECT_NEAR(length(camera.target() - target), 0.0F, kTolerance);
        EXPECT_FLOAT_EQ(camera.distance(), distance);
        for (const Vec3 corner : corners(kLarge)) {
            const Vec3 ndc = to_ndc(camera, corner);
            // A perspective camera inside the box cannot hold a corner
            // behind it; every corner in front must be before the far plane.
            if (camera.is_perspective() &&
                dot(corner - camera.eye(), camera.target() - camera.eye()) <= 0.0F) {
                continue;
            }
            SCOPED_TRACE(testing::Message() << "view " << static_cast<int>(view));
            EXPECT_LE(ndc.z, 1.0F);
            if (!camera.is_perspective()) {
                EXPECT_GE(ndc.z, -1.0F);
            }
        }
    }
}

TEST(CameraOrbit, KeepsTheTargetAndTheDistance) {
    Camera camera = Camera::standard(StandardView::Perspective);
    camera.fit(kBox, 1.0F);
    const Vec3 target = camera.target();
    const float distance = length(camera.eye() - target);
    camera.orbit(0.7F, 0.3F);
    EXPECT_NEAR(length(camera.target() - target), 0.0F, kTolerance);
    EXPECT_NEAR(length(camera.eye() - target), distance, distance * kTolerance);
}

TEST(CameraOrbit, ClampsThePitchShortOfThePoles) {
    constexpr float kMaxPitch = 89.0F * std::numbers::pi_v<float> / 180.0F;
    Camera camera = Camera::standard(StandardView::Perspective);
    camera.orbit(0.0F, 10.0F);
    EXPECT_NEAR(camera.pitch(), kMaxPitch, kTolerance);
    camera.orbit(0.0F, -20.0F);
    EXPECT_NEAR(camera.pitch(), -kMaxPitch, kTolerance);
}

// The target is under the cursor before a drag: after pan(dx, dy) it sits
// at (dx / aspect, dy) on the screen.
TEST(CameraPan, MovesTheTargetByTheDragInDeviceCoordinates) {
    constexpr float kAspect = 2.0F;
    for (const StandardView view : {StandardView::Top, StandardView::Front, StandardView::Right}) {
        Camera camera = Camera::standard(view);
        camera.fit(kBox, kAspect);
        const Vec3 target = camera.target();
        camera.pan(0.5F, -0.25F);
        const Vec3 ndc = to_ndc(camera, target, kAspect);
        EXPECT_NEAR(ndc.x, 0.25F, kTolerance);
        EXPECT_NEAR(ndc.y, -0.25F, kTolerance);
    }
}

// A camera aimed beside the axis, and one that looks straight down, too: a
// scene turned with the camera stays where it was on the screen.
TEST(CameraTurnAbout, SeesTheSameOfASceneTurnedWithIt) {
    constexpr float kAspect = 1.5F;
    constexpr float kAngle = 0.7F;
    constexpr Vec3 kAxis{.x = 3.0F, .y = -2.0F, .z = 5.0F};
    constexpr Vec3 kPoint{.x = 1.0F, .y = 2.0F, .z = 3.0F};
    const float x = kPoint.x - kAxis.x;
    const float y = kPoint.y - kAxis.y;
    const Vec3 turned{.x = kAxis.x + (x * std::cos(kAngle)) - (y * std::sin(kAngle)),
                      .y = kAxis.y + (x * std::sin(kAngle)) + (y * std::cos(kAngle)),
                      .z = kPoint.z};
    for (const StandardView view :
         {StandardView::Top, StandardView::Front, StandardView::Right, StandardView::Perspective}) {
        Camera camera = Camera::standard(view);
        camera.fit(kBox, kAspect);
        camera.pan(0.3F, 0.2F);
        const float distance = camera.distance();
        const float pitch = camera.pitch();
        const Vec3 before = to_ndc(camera, kPoint, kAspect);
        camera.turn_about(kAxis, kAngle);
        const Vec3 after = to_ndc(camera, turned, kAspect);
        EXPECT_NEAR(after.x, before.x, kTolerance);
        EXPECT_NEAR(after.y, before.y, kTolerance);
        EXPECT_FLOAT_EQ(camera.distance(), distance);
        EXPECT_FLOAT_EQ(camera.pitch(), pitch);
    }
}

TEST(CameraTurnAbout, IgnoresWhatIsNotFinite) {
    constexpr float kNowhere = std::numeric_limits<float>::infinity();
    Camera camera = Camera::standard(StandardView::Perspective);
    const float yaw = camera.yaw();
    camera.turn_about(kOrigin, kNowhere);
    camera.turn_about({.x = kNowhere, .y = 0.0F, .z = 0.0F}, 1.0F);
    EXPECT_FLOAT_EQ(camera.yaw(), yaw);
    EXPECT_FLOAT_EQ(camera.target().x, 0.0F);
}

TEST(CameraZoom, DividesTheDistanceWithinItsLimits) {
    Camera camera = Camera::standard(StandardView::Front);
    const float distance = camera.distance();
    camera.zoom(2.0F);
    EXPECT_FLOAT_EQ(camera.distance(), distance / 2.0F);
    camera.zoom(1e12F);
    EXPECT_FLOAT_EQ(camera.distance(), Camera::kMinDistance);
    camera.zoom(1e-12F);
    EXPECT_FLOAT_EQ(camera.distance(), Camera::kMaxDistance);
}

TEST(CameraZoom, IgnoresAFactorThatIsNotPositiveAndFinite) {
    Camera camera = Camera::standard(StandardView::Front);
    const float distance = camera.distance();
    for (const float factor : {0.0F, -2.0F, std::numeric_limits<float>::infinity(),
                               std::numeric_limits<float>::quiet_NaN()}) {
        camera.zoom(factor);
        EXPECT_FLOAT_EQ(camera.distance(), distance);
    }
}

}  // namespace
}  // namespace lilivy::core
