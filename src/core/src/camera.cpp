// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/camera.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/vec.hpp"

namespace lilivy::core {
namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kDegree = kPi / 180.0F;
constexpr float kQuarterTurn = kPi / 2;
constexpr float kFullTurn = kPi * 2;

/// The perspective view's heading and elevation: from the front, a little to
/// the right, and above.
constexpr float kPerspectiveYaw = 120.0F * kDegree;
constexpr float kPerspectivePitch = -30.0F * kDegree;

/// Where a standard camera starts, before any fit.
constexpr float kStandardDistance = 100.0F;  // mm

/// How much wider than the box a fitted view is.
constexpr float kFitMargin = 1.1F;

/// The clip planes reach this many times the larger of the held sphere's
/// farthest point from the target and the camera's distance, beyond the
/// target either way.
constexpr float kDepthReach = 4.0F;

/// The perspective near plane, as a fraction of the distance: the camera
/// cannot see closer than this, and the depth buffer's precision is set by
/// how far beyond it the far plane lies.
constexpr float kNearFraction = 0.01F;

float valid_aspect(float aspect) noexcept {
    return std::isfinite(aspect) && aspect > 0.0F ? aspect : 1.0F;
}

struct Sphere {
    Vec3 centre;
    float radius;
};

/// The sphere through the corners of `box`, in single precision, or none if
/// that is not finite.
std::optional<Sphere> bounding_sphere(const Aabb& box) noexcept {
    const Vec3 low{.x = static_cast<float>(box.min.x),
                   .y = static_cast<float>(box.min.y),
                   .z = static_cast<float>(box.min.z)};
    const Vec3 high{.x = static_cast<float>(box.max.x),
                    .y = static_cast<float>(box.max.y),
                    .z = static_cast<float>(box.max.z)};
    const Sphere sphere{.centre = (low + high) * (1.0F / 2), .radius = length(high - low) / 2};
    if (!std::isfinite(sphere.centre.x) || !std::isfinite(sphere.centre.y) ||
        !std::isfinite(sphere.centre.z) || !std::isfinite(sphere.radius)) {
        return std::nullopt;
    }
    return sphere;
}

}  // namespace

Camera::Camera(bool perspective, float yaw, float pitch) noexcept
    : perspective_{perspective}, distance_{kStandardDistance}, yaw_{yaw}, pitch_{pitch} {}

Camera Camera::standard(StandardView view) noexcept {
    switch (view) {
        case StandardView::Top:
            return {false, kQuarterTurn, -kQuarterTurn};
        case StandardView::Front:
            return {false, kQuarterTurn, 0.0F};
        case StandardView::Right:
            return {false, kPi, 0.0F};
        case StandardView::Perspective:
            return {true, kPerspectiveYaw, kPerspectivePitch};
    }
    return {true, kPerspectiveYaw, kPerspectivePitch};
}

Vec3 Camera::forward() const noexcept {
    return {.x = std::cos(pitch_) * std::cos(yaw_),
            .y = std::cos(pitch_) * std::sin(yaw_),
            .z = std::sin(pitch_)};
}

// From the heading alone, so that it stays defined looking straight down.
Vec3 Camera::right() const noexcept {
    return {.x = std::sin(yaw_), .y = -std::cos(yaw_), .z = 0.0F};
}

Vec3 Camera::up() const noexcept { return cross(right(), forward()); }

Vec3 Camera::eye() const noexcept { return target_ - (forward() * distance_); }

Mat4 Camera::view() const noexcept { return look_at(eye(), target_, up()); }

float Camera::depth_reach() const noexcept {
    const float held = length(held_centre_ - target_) + held_radius_;
    return kDepthReach * std::max(held, distance_);
}

Mat4 Camera::projection(float aspect) const noexcept {
    const float ratio = valid_aspect(aspect);
    const float reach = depth_reach();
    if (perspective_) {
        return perspective(kFieldOfView, ratio, distance_ * kNearFraction, distance_ + reach);
    }
    const float half_height = distance_ * std::tan(kFieldOfView / 2);
    const float half_width = half_height * ratio;
    return orthographic(-half_width, half_width, -half_height, half_height, distance_ - reach,
                        distance_ + reach);
}

Ray Camera::ray_at(float ndc_x, float ndc_y, float aspect) const noexcept {
    const float ratio = valid_aspect(aspect);
    const float half_tangent = std::tan(kFieldOfView / 2);
    // The offset across the view, per unit of distance along the sight line.
    const Vec3 across =
        (right() * (ndc_x * half_tangent * ratio)) + (up() * (ndc_y * half_tangent));
    if (perspective_) {
        // From where the ray crosses the near plane, which projection()
        // places distance × kNearFraction in front of the eye: nothing
        // nearer is drawn, so nothing nearer may be picked. `across` is
        // square to forward(), so the ray's forward component is 1 / |d|.
        const Vec3 sight = forward() + across;
        const Vec3 direction = normalized(sight);
        return {.origin = eye() + (sight * (distance_ * kNearFraction)), .direction = direction};
    }
    // The orthographic near plane, where projection() places it: distance −
    // reach in front of the eye, behind it when that is negative.
    const Vec3 on_eye_plane = eye() + (across * distance_);
    return {.origin = on_eye_plane + (forward() * (distance_ - depth_reach())),
            .direction = forward()};
}

void Camera::orbit(float dyaw, float dpitch) noexcept {
    if (!std::isfinite(dyaw) || !std::isfinite(dpitch)) {
        return;
    }
    yaw_ = std::remainder(yaw_ + dyaw, kFullTurn);
    pitch_ = std::clamp(pitch_ + dpitch, -kMaxOrbitPitch, kMaxOrbitPitch);
}

void Camera::turn_about(Vec3 axis, float angle) noexcept {
    if (!std::isfinite(angle) || !std::isfinite(axis.x) || !std::isfinite(axis.y)) {
        return;
    }
    const float cosine = std::cos(angle);
    const float sine = std::sin(angle);
    const Vec3 arm = target_ - axis;
    target_.x = axis.x + (arm.x * cosine) - (arm.y * sine);
    target_.y = axis.y + (arm.x * sine) + (arm.y * cosine);
    yaw_ = std::remainder(yaw_ + angle, kFullTurn);
}

void Camera::pan(float dx, float dy) noexcept {
    if (!std::isfinite(dx) || !std::isfinite(dy)) {
        return;
    }
    const float half_height = distance_ * std::tan(kFieldOfView / 2);
    target_ = target_ - (right() * (dx * half_height)) - (up() * (dy * half_height));
}

void Camera::zoom(float factor) noexcept {
    if (!std::isfinite(factor) || factor <= 0.0F) {
        return;
    }
    distance_ = std::clamp(distance_ / factor, kMinDistance, kMaxDistance);
}

void Camera::hold(const Aabb& box) noexcept {
    if (const std::optional<Sphere> sphere = bounding_sphere(box)) {
        held_centre_ = sphere->centre;
        held_radius_ = sphere->radius;
    }
}

void Camera::fit(const Aabb& box, float aspect) noexcept {
    const std::optional<Sphere> sphere = bounding_sphere(box);
    if (!sphere) {
        return;
    }
    const float radius = sphere->radius;
    const float ratio = valid_aspect(aspect);
    const float half_tangent = std::tan(kFieldOfView / 2);
    float fitted = 0.0F;
    if (perspective_) {
        // The bounding sphere inside the narrower of the two half-angles.
        const float half_angle = std::min(kFieldOfView / 2, std::atan(half_tangent * ratio));
        fitted = radius * kFitMargin / std::sin(half_angle);
    } else {
        // The bounding sphere inside the shorter side of the view.
        fitted = radius * kFitMargin / std::min(1.0F, ratio) / half_tangent;
    }
    target_ = sphere->centre;
    held_centre_ = sphere->centre;
    held_radius_ = radius;
    distance_ = std::clamp(fitted, kMinDistance, kMaxDistance);
}

}  // namespace lilivy::core
