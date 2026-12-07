// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/pick.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/core/wireframe.hpp"

namespace lilivy::core {
namespace {

constexpr float kTolerance = 1e-3F;

// A unit cube's six faces, each with positions of its own and wound
// outward, as tessellation gives them.
Mesh unit_cube() {
    Mesh mesh;
    struct Face {
        Point3 origin;
        Point3 u;
        Point3 v;
    };
    const std::array faces{
        Face{{0, 0, 0}, {0, 1, 0}, {1, 0, 0}}, Face{{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},
        Face{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}}, Face{{0, 1, 0}, {0, 0, 1}, {1, 0, 0}},
        Face{{0, 0, 0}, {0, 0, 1}, {0, 1, 0}}, Face{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
    };
    for (const Face& face : faces) {
        const auto first = static_cast<std::uint32_t>(mesh.positions.size());
        const auto corner = [&](double a, double b) {
            return Point3{.x = face.origin.x + (a * face.u.x) + (b * face.v.x),
                          .y = face.origin.y + (a * face.u.y) + (b * face.v.y),
                          .z = face.origin.z + (a * face.u.z) + (b * face.v.z)};
        };
        mesh.positions.push_back(corner(0, 0));
        mesh.positions.push_back(corner(1, 0));
        mesh.positions.push_back(corner(1, 1));
        mesh.positions.push_back(corner(0, 1));
        mesh.triangles.push_back({first, first + 1, first + 2});
        mesh.triangles.push_back({first, first + 2, first + 3});
    }
    return mesh;
}

Ray ray(Vec3 origin, Vec3 direction) { return {.origin = origin, .direction = direction}; }

// How far `point` lies from the line of `ray`, and how far along it.
struct Offset {
    float across;
    float along;
};

Offset offset(const Ray& ray, Vec3 point) {
    const Vec3 to_point = point - ray.origin;
    const float along = dot(to_point, ray.direction);
    return {.across = length(to_point - (ray.direction * along)), .along = along};
}

constexpr std::array kViews{StandardView::Top, StandardView::Front, StandardView::Right,
                            StandardView::Perspective};

// The ray through the centre of every standard view runs through the
// camera's target, in front of where it starts, with a unit direction.
TEST(CameraRayAt, CentreOfEachViewPassesThroughTheTarget) {
    for (const StandardView view : kViews) {
        const Camera camera = Camera::standard(view);
        const Ray centre = camera.ray_at(0.0F, 0.0F, 1.5F);
        const Offset target = offset(centre, camera.target());
        EXPECT_NEAR(target.across, 0.0F, kTolerance) << static_cast<int>(view);
        EXPECT_GT(target.along, 0.0F) << static_cast<int>(view);
        EXPECT_NEAR(length(centre.direction), 1.0F, kTolerance) << static_cast<int>(view);
    }
}

// A ray through any point of the screen runs through every world point the
// view draws there: projection and ray agree, in both kinds of view.
TEST(CameraRayAt, AgreesWithTheProjection) {
    constexpr float kAspect = 1.5F;
    constexpr Vec3 kPoint{.x = 12.0F, .y = -7.0F, .z = 5.0F};
    for (const StandardView view : kViews) {
        const Camera camera = Camera::standard(view);
        const Vec3 ndc = transform_point(camera.projection(kAspect) * camera.view(), kPoint);
        const Ray through = camera.ray_at(ndc.x, ndc.y, kAspect);
        const Offset point = offset(through, kPoint);
        EXPECT_NEAR(point.across, 0.0F, 1e-2F) << static_cast<int>(view);
        EXPECT_GT(point.along, 0.0F) << static_cast<int>(view);
    }
}

// An orthographic ray starts on the near clip plane, behind the eye when the
// scene reaches past it: an object behind the eye of a top view is drawn,
// so a click must meet it.
TEST(CameraRayAt, OrthographicRayStartsBehindTheEye) {
    Camera camera = Camera::standard(StandardView::Top);
    camera.fit({.min = {.x = -1, .y = -1, .z = -500}, .max = {.x = 1, .y = 1, .z = 500}}, 1.0F);
    const Ray down = camera.ray_at(0.0F, 0.0F, 1.0F);
    EXPECT_GT(down.origin.z, camera.eye().z);
    EXPECT_GT(down.origin.z, 500.0F);
}

// A square facing the camera of the front view, `ahead` millimetres in
// front of its eye, which looks along +Y from y = −100.
Mesh wall(double ahead) {
    const double y = -100.0 + ahead;
    return {.positions = {{-10, y, -10}, {10, y, -10}, {10, y, 10}, {-10, y, 10}},
            .normals = {},
            .triangles = {{0, 1, 2}, {0, 2, 3}}};
}

// A perspective ray starts on the near plane, 1% of the distance in front
// of the eye: what lies nearer is clipped from the view, and is not hit.
TEST(CameraRayAt, PerspectiveRayStartsOnTheNearPlane) {
    Camera camera = Camera::standard(StandardView::Perspective);
    camera.orbit(std::numbers::pi_v<float> / 2 - camera.yaw(), -camera.pitch());
    ASSERT_NEAR(camera.eye().y, -100.0F, kTolerance);
    const Ray centre = camera.ray_at(0.0F, 0.0F, 1.0F);
    EXPECT_FALSE(pick_mesh(centre, wall(0.5)).has_value());
    const auto hit = pick_mesh(centre, wall(2.0));
    ASSERT_TRUE(hit.has_value());
    EXPECT_NEAR(*hit, 1.0F, kTolerance);
}

TEST(PickMesh, RayFromOutsideHitsTheNearFace) {
    const auto hit = pick_mesh(ray({0.5F, 0.5F, 5.0F}, {0.0F, 0.0F, -1.0F}), unit_cube());
    ASSERT_TRUE(hit.has_value());
    EXPECT_NEAR(*hit, 4.0F, kTolerance);
}

TEST(PickMesh, RayPointingAwayMisses) {
    EXPECT_FALSE(pick_mesh(ray({0.5F, 0.5F, 5.0F}, {0.0F, 0.0F, 1.0F}), unit_cube()).has_value());
}

// A ray in the plane of a triangle, running across it, meets it edge-on:
// no hit, rather than the NaN distance a division by its zero determinant
// would give.
TEST(PickMesh, RayInTheTrianglesPlaneMisses) {
    const Mesh triangle{
        .positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, .normals = {}, .triangles = {{0, 1, 2}}};
    EXPECT_FALSE(pick_mesh(ray({-1.0F, 0.25F, 0.0F}, {1.0F, 0.0F, 0.0F}), triangle).has_value());
}

TEST(PickMesh, RayFromInsideHitsTheFarFace) {
    const auto hit = pick_mesh(ray({0.5F, 0.5F, 0.25F}, {0.0F, 0.0F, 1.0F}), unit_cube());
    ASSERT_TRUE(hit.has_value());
    EXPECT_NEAR(*hit, 0.75F, kTolerance);
}

// A triangle whose index names no position is skipped, not read.
TEST(PickMesh, TriangleWithAnIndexOutOfRangeIsMissed) {
    Mesh mesh = unit_cube();
    for (auto& triangle : mesh.triangles) {
        triangle[2] = 1000;
    }
    EXPECT_FALSE(pick_mesh(ray({0.5F, 0.5F, 5.0F}, {0.0F, 0.0F, -1.0F}), mesh).has_value());
}

// Through the identity matrix, x and y in [−1, 1] fill a 200 × 200 view:
// (−0.5, 0) is pixel (50, 100) and (0.5, 0) pixel (150, 100).
const Polyline kAcross{.points = {{-0.5, 0, 0}, {0.5, 0, 0}}};

TEST(ScreenDistance, ToTheMiddleOfASegment) {
    EXPECT_NEAR(screen_distance(kAcross, Mat4::identity(), 200, 200, 100, 110), 10.0F, kTolerance);
}

TEST(ScreenDistance, ToTheEndsOfASegment) {
    EXPECT_NEAR(screen_distance(kAcross, Mat4::identity(), 200, 200, 40, 100), 10.0F, kTolerance);
    EXPECT_NEAR(screen_distance(kAcross, Mat4::identity(), 200, 200, 160, 108),
                std::hypot(10.0F, 8.0F), kTolerance);
}

TEST(ScreenDistance, NearestOfSeveralSegments) {
    const Polyline corner{.points = {{-0.5, 0, 0}, {0.5, 0, 0}, {0.5, 0.5, 0}}};
    // Pixel (155, 70) is 5 pixels right of the second segment, x = 150.
    EXPECT_NEAR(screen_distance(corner, Mat4::identity(), 200, 200, 155, 70), 5.0F, kTolerance);
}

TEST(ScreenDistance, LineOfOnePointIsInfinitelyFar) {
    const Polyline point{.points = {{0, 0, 0}}};
    EXPECT_TRUE(std::isinf(screen_distance(point, Mat4::identity(), 200, 200, 100, 100)));
}

// A perspective projection looks down −Z with its near plane at 0.1: a
// segment behind the eye, or between it and the near plane, is not drawn
// and is left out.
TEST(ScreenDistance, SegmentNearerThanTheNearPlaneIsLeftOut) {
    const Mat4 projection = perspective(1.0F, 1.0F, 0.1F, 100.0F);
    const Polyline behind{.points = {{0, 0, 1}, {0, 0, 2}}};
    EXPECT_TRUE(std::isinf(screen_distance(behind, projection, 200, 200, 100, 100)));
    const Polyline too_near{.points = {{0, 0, -0.05}, {0, 0, -0.01}}};
    EXPECT_TRUE(std::isinf(screen_distance(too_near, projection, 200, 200, 100, 100)));
    const Polyline in_front{.points = {{0, 0, -5}, {0, 0, -10}}};
    EXPECT_NEAR(screen_distance(in_front, projection, 200, 200, 100, 100), 0.0F, kTolerance);
}

// A segment from in front of the eye to behind it is drawn up to the near
// plane, and can be picked anywhere along that part: here the line x = 1,
// which crosses the right half of the view.
TEST(ScreenDistance, SegmentThroughTheNearPlaneIsCutThere) {
    const Mat4 projection = perspective(1.0F, 1.0F, 0.1F, 100.0F);
    const Polyline through_the_eye{.points = {{1, 0, -5}, {1, 0, 1}}};
    const Vec3 at = transform_point(projection, {.x = 1.0F, .y = 0.0F, .z = -2.0F});
    const float pixel_x = (at.x + 1.0F) * 100.0F;
    ASSERT_LT(pixel_x, 200.0F);
    EXPECT_NEAR(screen_distance(through_the_eye, projection, 200, 200, pixel_x, 100), 0.0F, 1e-2F);
}

}  // namespace
}  // namespace lilivy::core
