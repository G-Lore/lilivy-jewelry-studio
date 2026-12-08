// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/gumball.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/vec.hpp"

namespace lilivy::core {
namespace {

constexpr float kWidth = 800.0F;
constexpr float kHeight = 600.0F;
constexpr Point3 kOrigin{.x = 0.0, .y = 0.0, .z = 0.0};

/// A standard view of `kWidth` × `kHeight` pixels, and the gumball it
/// draws at the origin.
struct Scene {
    Camera camera;
    Mat4 view_projection;
    std::vector<GumballLine> lines;

    explicit Scene(StandardView view)
        : camera{Camera::standard(view)},
          view_projection{camera.projection(kWidth / kHeight) * camera.view()},
          lines{gumball_lines(kOrigin, camera, kHeight)} {}

    /// Where the view draws `point`, in pixels from the top-left.
    [[nodiscard]] std::array<float, 2> pixel(const Point3& point) const {
        const Vec3 ndc = transform_point(view_projection, {.x = static_cast<float>(point.x),
                                                           .y = static_cast<float>(point.y),
                                                           .z = static_cast<float>(point.z)});
        return {(ndc.x + 1.0F) / 2.0F * kWidth, (1.0F - ndc.y) / 2.0F * kHeight};
    }

    [[nodiscard]] std::optional<Handle> hit(const Point3& point) const {
        const auto [x, y] = pixel(point);
        return hit_handle(lines, view_projection, kWidth, kHeight, x, y);
    }

    /// The cursor's ray at pixel (`x`, `y`).
    [[nodiscard]] Ray ray(float x, float y) const {
        return camera.ray_at((2.0F * x / kWidth) - 1.0F, 1.0F - (2.0F * y / kHeight),
                             kWidth / kHeight);
    }

    [[nodiscard]] bool has(Handle handle) const {
        return std::ranges::any_of(
            lines, [handle](const GumballLine& line) { return line.handle == handle; });
    }

    /// An arrow's length in millimetres: its tip's distance from the centre.
    [[nodiscard]] double arrow() const {
        for (const GumballLine& line : lines) {
            if (line.handle.kind == HandleKind::Move && line.line.points.size() == 2) {
                const Point3& tip = line.line.points.back();
                return std::hypot(tip.x, tip.y, tip.z);
            }
        }
        return 0.0;
    }
};

constexpr Handle move(GumballAxis axis) { return {.kind = HandleKind::Move, .axis = axis}; }
constexpr Handle turn(GumballAxis axis) { return {.kind = HandleKind::Rotate, .axis = axis}; }
constexpr Handle grow(GumballAxis axis) { return {.kind = HandleKind::Scale, .axis = axis}; }

Point3 along(GumballAxis axis, double distance) {
    const Vector3 unit = axis_vector(axis);
    return {.x = unit.x * distance, .y = unit.y * distance, .z = unit.z * distance};
}

/// The point at `degrees` round the ring of `axis`, `radius` from the origin.
Point3 on_ring(GumballAxis axis, double radius, double degrees) {
    const double angle = degrees * std::numbers::pi / 180.0;
    const Vector3 unit = axis_vector(axis);
    // The ring's first direction is the next axis round, its second the one after.
    const Vector3 from{.x = unit.z, .y = unit.x, .z = unit.y};
    const Vector3 toward{.x = unit.y, .y = unit.z, .z = unit.x};
    return {.x = radius * ((from.x * std::cos(angle)) + (toward.x * std::sin(angle))),
            .y = radius * ((from.y * std::cos(angle)) + (toward.y * std::sin(angle))),
            .z = radius * ((from.z * std::cos(angle)) + (toward.z * std::sin(angle)))};
}

// An arrow is the same number of pixels long at any zoom.
TEST(Gumball, KeepsItsSizeOnTheScreen) {
    Scene scene(StandardView::Top);
    const auto [cx, cy] = scene.pixel(kOrigin);
    const auto [tx, ty] = scene.pixel(along(GumballAxis::X, scene.arrow()));
    EXPECT_NEAR(std::hypot(tx - cx, ty - cy), kGumballPixels, 0.5F);

    scene.camera.zoom(4.0F);
    const Scene zoomed = [&scene] {
        Scene result(StandardView::Top);
        result.camera = scene.camera;
        result.view_projection = result.camera.projection(kWidth / kHeight) * result.camera.view();
        result.lines = gumball_lines(kOrigin, result.camera, kHeight);
        return result;
    }();
    const auto [zx, zy] = zoomed.pixel(kOrigin);
    const auto [ztx, zty] = zoomed.pixel(along(GumballAxis::X, zoomed.arrow()));
    EXPECT_NEAR(std::hypot(ztx - zx, zty - zy), kGumballPixels, 0.5F);
    EXPECT_NEAR(zoomed.arrow() * 4.0, scene.arrow(), 1e-6);
}

// A handle seen edge-on is left out: in each orthographic view the arrow
// toward the eye and the two rings seen edge-on.
TEST(Gumball, LeavesOutHandlesSeenEdgeOn) {
    const Scene top(StandardView::Top);
    EXPECT_FALSE(top.has(move(GumballAxis::Z)));
    EXPECT_FALSE(top.has(grow(GumballAxis::Z)));
    EXPECT_FALSE(top.has(turn(GumballAxis::X)));
    EXPECT_FALSE(top.has(turn(GumballAxis::Y)));
    EXPECT_TRUE(top.has(move(GumballAxis::X)));
    EXPECT_TRUE(top.has(turn(GumballAxis::Z)));

    const Scene front(StandardView::Front);
    EXPECT_FALSE(front.has(move(GumballAxis::Y)));
    EXPECT_TRUE(front.has(turn(GumballAxis::Y)));
    EXPECT_FALSE(front.has(turn(GumballAxis::Z)));

    const Scene right(StandardView::Right);
    EXPECT_FALSE(right.has(move(GumballAxis::X)));
    EXPECT_TRUE(right.has(turn(GumballAxis::X)));

    const Scene perspective(StandardView::Perspective);
    for (const GumballAxis axis : {GumballAxis::X, GumballAxis::Y, GumballAxis::Z}) {
        EXPECT_TRUE(perspective.has(move(axis)));
        EXPECT_TRUE(perspective.has(turn(axis)));
        EXPECT_TRUE(perspective.has(grow(axis)));
    }
}

// In every orthographic view, the cursor on an arrow's shaft takes the
// arrow, on its square the square, and on the ring the view faces the
// ring; far from all of them, nothing.
TEST(Gumball, HitsTheHandleUnderTheCursor) {
    struct Case {
        StandardView view;
        GumballAxis facing;  // The ring the view looks straight at.
        GumballAxis across;  // An arrow the view shows.
    };
    for (const Case& test : {Case{StandardView::Top, GumballAxis::Z, GumballAxis::X},
                             Case{StandardView::Top, GumballAxis::Z, GumballAxis::Y},
                             Case{StandardView::Front, GumballAxis::Y, GumballAxis::X},
                             Case{StandardView::Front, GumballAxis::Y, GumballAxis::Z},
                             Case{StandardView::Right, GumballAxis::X, GumballAxis::Y},
                             Case{StandardView::Right, GumballAxis::X, GumballAxis::Z}}) {
        const Scene scene(test.view);
        const double size = scene.arrow();
        EXPECT_EQ(scene.hit(along(test.across, 0.85 * size)), move(test.across));
        EXPECT_EQ(scene.hit(along(test.across, 0.5 * size)), grow(test.across));
        EXPECT_EQ(scene.hit(on_ring(test.facing, 0.7 * size, 45.0)), turn(test.facing));
        EXPECT_EQ(scene.hit(on_ring(test.facing, 0.4 * size, 45.0)), std::nullopt);
        EXPECT_EQ(scene.hit(along(test.across, 1.5 * size)), std::nullopt);
    }
}

// Dragging the X arrow in Top moves along X by as much as the cursor moves
// across the screen, in millimetres at the view's scale.
TEST(GumballDrag, MoveFollowsTheCursorAlongTheAxis) {
    const Scene scene(StandardView::Top);
    const auto [x, y] = scene.pixel(along(GumballAxis::X, 0.85 * scene.arrow()));
    const auto drag = GumballDrag::start(move(GumballAxis::X), kOrigin, scene.ray(x, y));
    ASSERT_TRUE(drag);
    // A point of the scene off the axis, too: only the cursor's X counts.
    const auto moved = drag->at(scene.ray(x + 60.0F, y + 25.0F));
    ASSERT_TRUE(moved);
    const double per_pixel = 2.0 * std::tan(static_cast<double>(Camera::kFieldOfView) / 2.0) *
                             static_cast<double>(scene.camera.distance()) /
                             static_cast<double>(kHeight);
    const Point3 origin = moved->apply(kOrigin);
    EXPECT_NEAR(origin.x, 60.0 * per_pixel, 1e-3);
    EXPECT_NEAR(origin.y, 0.0, 1e-9);
    EXPECT_NEAR(origin.z, 0.0, 1e-9);

    // A snap stands in for the cursor: the grabbed point goes onto it,
    // taken onto the axis.
    const Point3 grabbed = along(GumballAxis::X, 0.85 * scene.arrow());
    const auto snapped = drag->at(Point3{.x = 30.0, .y = 7.0, .z = 2.0});
    ASSERT_TRUE(snapped);
    EXPECT_NEAR(snapped->apply(grabbed).x, 30.0, 1e-3);
    EXPECT_NEAR(snapped->apply(grabbed).y, 0.0, 1e-9);
}

// A ray along the axis cannot drag its arrow.
TEST(GumballDrag, RefusesARayAlongTheAxis) {
    const Ray down{.origin = {.x = 0.0F, .y = 0.0F, .z = 50.0F},
                   .direction = {.x = 0.0F, .y = 0.0F, .z = -1.0F}};
    EXPECT_FALSE(GumballDrag::start(move(GumballAxis::Z), kOrigin, down));
    EXPECT_FALSE(GumballDrag::start(turn(GumballAxis::X), kOrigin, down));
    // A scale square grabbed at the centre has no ratio to keep.
    EXPECT_FALSE(GumballDrag::start(grow(GumballAxis::X), kOrigin, down));
}

// What the ray meets only behind where it starts, past a plane's horizon
// or an axis's vanishing point in perspective, gives nothing: the caller
// keeps the last transform rather than jumping to the far side.
TEST(GumballDrag, IgnoresWhatLiesBehindTheRay) {
    const Ray down{.origin = {.x = 5.0F, .y = 0.0F, .z = 50.0F},
                   .direction = {.x = 0.0F, .y = 0.0F, .z = -1.0F}};
    const auto turning = GumballDrag::start(turn(GumballAxis::Z), kOrigin, down);
    ASSERT_TRUE(turning);
    const Ray up{.origin = {.x = 0.0F, .y = 5.0F, .z = 10.0F},
                 .direction = {.x = 0.0F, .y = 0.0F, .z = 1.0F}};
    EXPECT_FALSE(turning->at(up));

    const auto moving = GumballDrag::start(move(GumballAxis::X), kOrigin, down);
    ASSERT_TRUE(moving);
    // Its nearest approach to the X axis lies behind its origin.
    const Ray away{.origin = {.x = 20.0F, .y = 0.0F, .z = 10.0F},
                   .direction = {.x = std::numbers::sqrt2_v<float> / 2,
                                 .y = 0.0F,
                                 .z = std::numbers::sqrt2_v<float> / 2}};
    EXPECT_FALSE(moving->at(away));
}

// From +X round the Z ring to +Y is a quarter turn, counter-clockwise from
// the top: +X goes to +Y.
TEST(GumballDrag, RotateAQuarterTurn) {
    const Scene scene(StandardView::Top);
    const double radius = 0.7 * scene.arrow();
    const auto [px, py] = scene.pixel(on_ring(GumballAxis::Z, radius, 0.0));
    const auto drag = GumballDrag::start(turn(GumballAxis::Z), kOrigin, scene.ray(px, py));
    ASSERT_TRUE(drag);
    const auto [qx, qy] = scene.pixel(on_ring(GumballAxis::Z, radius, 90.0));
    const auto turned = drag->at(scene.ray(qx, qy));
    ASSERT_TRUE(turned);
    const Point3 x_axis = turned->apply(Point3{.x = 1.0, .y = 0.0, .z = 0.0});
    EXPECT_NEAR(x_axis.x, 0.0, 1e-4);
    EXPECT_NEAR(x_axis.y, 1.0, 1e-4);
    EXPECT_NEAR(x_axis.z, 0.0, 1e-9);
}

// A scale square dragged twice as far from the centre scales by 2; one
// dragged through the centre gives nothing, and the caller keeps the last.
TEST(GumballDrag, ScaleIsTheRatioOfDistances) {
    const Ray at_ten{.origin = {.x = 10.0F, .y = 0.0F, .z = 50.0F},
                     .direction = {.x = 0.0F, .y = 0.0F, .z = -1.0F}};
    const auto drag = GumballDrag::start(grow(GumballAxis::X), kOrigin, at_ten);
    ASSERT_TRUE(drag);
    const auto doubled = drag->at(Ray{.origin = {.x = 20.0F, .y = 3.0F, .z = 50.0F},
                                      .direction = {.x = 0.0F, .y = 0.0F, .z = -1.0F}});
    ASSERT_TRUE(doubled);
    EXPECT_NEAR(doubled->scale_factor(), 2.0, 1e-9);
    EXPECT_FALSE(drag->at(Point3{.x = -5.0, .y = 0.0, .z = 0.0}));
    EXPECT_FALSE(drag->at(Point3{.x = 0.0, .y = 0.0, .z = 0.0}));
}

}  // namespace
}  // namespace lilivy::core
