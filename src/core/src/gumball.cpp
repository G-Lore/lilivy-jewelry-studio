// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/gumball.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/core/wireframe.hpp"

namespace lilivy::core {
namespace {

/// The handles' places, as fractions of an arrow's length.
constexpr double kArrowStart = 0.2;
constexpr double kHeadLength = 0.12;
constexpr double kHeadWidth = 0.05;
constexpr double kSquareAt = 0.5;
constexpr double kSquareHalf = 0.05;
constexpr double kRingRadius = 0.7;
constexpr int kRingSegments = 64;

/// An arrow (and its square) is left out when its axis is within this
/// cosine of the line of sight; a ring when its axis is this near square
/// to it.
constexpr double kArrowEdgeOn = 0.97;
constexpr double kRingEdgeOn = 0.15;

/// Below this, two directions are parallel and a vector has no length.
constexpr double kParallel = 1e-9;

constexpr double kHalfTurn = 180.0;

Vector3 to_vector(Vec3 vector) noexcept {
    return {.x = static_cast<double>(vector.x),
            .y = static_cast<double>(vector.y),
            .z = static_cast<double>(vector.z)};
}

Vector3 operator-(const Point3& lhs, const Point3& rhs) noexcept {
    return {.x = lhs.x - rhs.x, .y = lhs.y - rhs.y, .z = lhs.z - rhs.z};
}

Point3 operator+(const Point3& point, const Vector3& by) noexcept {
    return {.x = point.x + by.x, .y = point.y + by.y, .z = point.z + by.z};
}

Vector3 operator*(const Vector3& vector, double scale) noexcept {
    return {.x = vector.x * scale, .y = vector.y * scale, .z = vector.z * scale};
}

double dot(const Vector3& lhs, const Vector3& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

Vector3 cross(const Vector3& lhs, const Vector3& rhs) noexcept {
    return {.x = (lhs.y * rhs.z) - (lhs.z * rhs.y),
            .y = (lhs.z * rhs.x) - (lhs.x * rhs.z),
            .z = (lhs.x * rhs.y) - (lhs.y * rhs.x)};
}

double norm(const Vector3& vector) noexcept { return std::hypot(vector.x, vector.y, vector.z); }

/// `vector` at unit length; one of no length stays as it is.
Vector3 unit(const Vector3& vector) noexcept {
    const double size = norm(vector);
    return size > kParallel ? vector * (1.0 / size) : vector;
}

/// The direction about `axis` that a ring's angle counts from, and the
/// one a quarter turn on: Y and Z for X, Z and X for Y, X and Y for Z, so
/// that a positive angle turns the first toward the second.
std::array<Vector3, 2> ring_basis(GumballAxis axis) noexcept {
    const Vector3 x{.x = 1.0, .y = 0.0, .z = 0.0};
    const Vector3 y{.x = 0.0, .y = 1.0, .z = 0.0};
    const Vector3 z{.x = 0.0, .y = 0.0, .z = 1.0};
    switch (axis) {
        case GumballAxis::X:
            return {y, z};
        case GumballAxis::Y:
            return {z, x};
        case GumballAxis::Z:
            return {x, y};
    }
    return {x, y};
}

/// The ray's origin and direction in double precision.
struct RayD {
    Point3 origin;
    Vector3 direction;
};

RayD to_double(const Ray& ray) noexcept {
    return {.origin = {.x = static_cast<double>(ray.origin.x),
                       .y = static_cast<double>(ray.origin.y),
                       .z = static_cast<double>(ray.origin.z)},
            .direction = unit(to_vector(ray.direction))};
}

/// How far along the line through `centre` along the unit `axis` lies its
/// point nearest `ray`; none if the two run parallel, or if that point is
/// nearest the part of the ray's line behind its origin (past the axis's
/// vanishing point, in perspective).
std::optional<double> axis_parameter(const Ray& ray, const Point3& centre,
                                     const Vector3& axis) noexcept {
    const RayD line = to_double(ray);
    const Vector3 apart = centre - line.origin;
    const double slant = dot(axis, line.direction);
    const double denominator = 1.0 - (slant * slant);
    if (denominator < kParallel) {
        return std::nullopt;
    }
    if ((dot(line.direction, apart) - (slant * dot(axis, apart))) / denominator < 0.0) {
        return std::nullopt;
    }
    return ((slant * dot(line.direction, apart)) - dot(axis, apart)) / denominator;
}

/// The angle in degrees, in (−180, 180], of `point` about `axis` through
/// `centre`, from the ring's first basis direction; none on the axis.
std::optional<double> angle_of(const Point3& point, const Point3& centre,
                               GumballAxis axis) noexcept {
    const auto [from, toward] = ring_basis(axis);
    const Vector3 offset = point - centre;
    const double along = dot(offset, from);
    const double across = dot(offset, toward);
    if (std::hypot(along, across) < kParallel) {
        return std::nullopt;
    }
    return std::atan2(across, along) * kHalfTurn / std::numbers::pi;
}

/// The pixel (from the top-left) where `view_projection` draws `point`;
/// none if it lies on or behind the eye plane.
std::optional<std::array<float, 2>> pixel_of(const Point3& point, const Mat4& view_projection,
                                             float width, float height) noexcept {
    const Vec3 at{.x = static_cast<float>(point.x),
                  .y = static_cast<float>(point.y),
                  .z = static_cast<float>(point.z)};
    constexpr std::size_t kW = 3;
    const float w = (view_projection.at(kW, 0) * at.x) + (view_projection.at(kW, 1) * at.y) +
                    (view_projection.at(kW, 2) * at.z) + view_projection.at(kW, kW);
    if (w <= 0.0F) {
        return std::nullopt;
    }
    const Vec3 ndc = transform_point(view_projection, at);
    return std::array{(ndc.x + 1.0F) / 2 * width, (1.0F - ndc.y) / 2 * height};
}

/// Whether the cursor at (`x`, `y`) lies within the screen box of `line`'s
/// points: inside a scale square, as near as it matters.
bool inside(const Polyline& line, const Mat4& view_projection, float width, float height, float x,
            float y) noexcept {
    float left = std::numeric_limits<float>::infinity();
    float top = std::numeric_limits<float>::infinity();
    float right = -std::numeric_limits<float>::infinity();
    float bottom = -std::numeric_limits<float>::infinity();
    for (const Point3& point : line.points) {
        const auto pixel = pixel_of(point, view_projection, width, height);
        if (!pixel) {
            return false;
        }
        left = std::min(left, (*pixel)[0]);
        right = std::max(right, (*pixel)[0]);
        top = std::min(top, (*pixel)[1]);
        bottom = std::max(bottom, (*pixel)[1]);
    }
    return x >= left && x <= right && y >= top && y <= bottom;
}

/// Rank among handles the same distance away: the first wins.
int rank(HandleKind kind) noexcept {
    switch (kind) {
        case HandleKind::Scale:
            return 0;
        case HandleKind::Move:
            return 1;
        case HandleKind::Rotate:
            return 2;
    }
    return 2;
}

}  // namespace

Vector3 axis_vector(GumballAxis axis) noexcept {
    switch (axis) {
        case GumballAxis::X:
            return {.x = 1.0, .y = 0.0, .z = 0.0};
        case GumballAxis::Y:
            return {.x = 0.0, .y = 1.0, .z = 0.0};
        case GumballAxis::Z:
            return {.x = 0.0, .y = 0.0, .z = 1.0};
    }
    return {.x = 1.0, .y = 0.0, .z = 0.0};
}

std::vector<GumballLine> gumball_lines(const Point3& centre, const Camera& camera, float height,
                                       float pixels) {
    const Vec3 eye = camera.eye();
    const Vector3 forward = unit(to_vector(camera.target() - eye));
    // The world length of one pixel at the centre's depth: the height a view
    // shows at a depth is that depth times 2 tan(fov / 2), in both
    // projections (an orthographic one at the camera's distance).
    const Point3 eye_point{.x = static_cast<double>(eye.x),
                           .y = static_cast<double>(eye.y),
                           .z = static_cast<double>(eye.z)};
    const double depth = camera.is_perspective() ? dot(centre - eye_point, forward)
                                                 : static_cast<double>(camera.distance());
    const double shown = 2.0 * std::tan(static_cast<double>(Camera::kFieldOfView) / 2.0) *
                         (depth > kParallel ? depth : static_cast<double>(camera.distance()));
    const double size =
        shown / std::max(static_cast<double>(height), 1.0) * static_cast<double>(pixels);
    const Vector3 toward_eye = camera.is_perspective() ? unit(eye_point - centre) : forward * -1.0;

    std::vector<GumballLine> lines;
    for (const GumballAxis axis : {GumballAxis::X, GumballAxis::Y, GumballAxis::Z}) {
        const Vector3 along = axis_vector(axis);
        const double facing = std::abs(dot(along, toward_eye));
        if (facing < kArrowEdgeOn) {
            // Across the screen from the arrow: its head and square spread
            // that way.
            const Vector3 side = unit(cross(toward_eye, along));
            const Point3 tip = centre + (along * size);
            lines.push_back({.handle = {.kind = HandleKind::Move, .axis = axis},
                             .line = {.points = {centre + (along * (kArrowStart * size)), tip}}});
            const Point3 head_base = centre + (along * ((1.0 - kHeadLength) * size));
            lines.push_back({.handle = {.kind = HandleKind::Move, .axis = axis},
                             .line = {.points = {head_base + (side * (kHeadWidth * size)), tip,
                                                 head_base + (side * (-kHeadWidth * size))}}});
            const Point3 middle = centre + (along * (kSquareAt * size));
            const Vector3 half_along = along * (kSquareHalf * size);
            const Vector3 half_side = side * (kSquareHalf * size);
            const Point3 first = middle + (half_along * -1.0) + (half_side * -1.0);
            lines.push_back(
                {.handle = {.kind = HandleKind::Scale, .axis = axis},
                 .line = {.points = {first, middle + half_along + (half_side * -1.0),
                                     middle + half_along + half_side,
                                     middle + (half_along * -1.0) + half_side, first}}});
        }
        if (facing > kRingEdgeOn) {
            const auto [from, toward] = ring_basis(axis);
            Polyline ring;
            ring.points.reserve(kRingSegments + 1);
            for (int step = 0; step <= kRingSegments; ++step) {
                const double angle = 2.0 * std::numbers::pi * step / kRingSegments;
                ring.points.push_back(centre + (from * (kRingRadius * size * std::cos(angle))) +
                                      (toward * (kRingRadius * size * std::sin(angle))));
            }
            lines.push_back(
                {.handle = {.kind = HandleKind::Rotate, .axis = axis}, .line = std::move(ring)});
        }
    }
    return lines;
}

std::optional<Handle> hit_handle(std::span<const GumballLine> lines, const Mat4& view_projection,
                                 float width, float height, float x, float y, float radius) {
    struct Hit {
        Handle handle;
        float distance;
    };
    std::vector<Hit> hits;
    for (const GumballLine& line : lines) {
        float distance = screen_distance(line.line, view_projection, width, height, x, y);
        if (line.handle.kind == HandleKind::Scale &&
            inside(line.line, view_projection, width, height, x, y)) {
            distance = 0.0F;
        }
        if (distance <= radius) {
            hits.push_back({.handle = line.handle, .distance = distance});
        }
    }
    if (hits.empty()) {
        return std::nullopt;
    }
    constexpr float kSameDistance = 1.0F;
    const float nearest = std::ranges::min(hits, {}, &Hit::distance).distance;
    std::erase_if(hits,
                  [nearest](const Hit& hit) { return hit.distance > nearest + kSameDistance; });
    return std::ranges::min(hits, {}, [](const Hit& hit) { return rank(hit.handle.kind); }).handle;
}

std::optional<GumballDrag> GumballDrag::start(Handle handle, const Point3& centre,
                                              const Ray& press) noexcept {
    const GumballDrag drag{handle, centre, 0.0};
    const std::optional<double> begun = drag.measure(press);
    if (!begun) {
        return std::nullopt;
    }
    if (handle.kind == HandleKind::Scale && std::abs(*begun) < kParallel) {
        return std::nullopt;
    }
    return GumballDrag{handle, centre, *begun};
}

std::optional<Transform> GumballDrag::at(const Ray& ray) const noexcept {
    return measure(ray).and_then([this](double now) { return transform_to(now); });
}

std::optional<Transform> GumballDrag::at(const Point3& point) const noexcept {
    return measure(point).and_then([this](double now) { return transform_to(now); });
}

std::optional<double> GumballDrag::measure(const Ray& ray) const noexcept {
    const Vector3 axis = axis_vector(handle_.axis);
    if (handle_.kind != HandleKind::Rotate) {
        return axis_parameter(ray, centre_, axis);
    }
    // Where the ray meets the ring's plane.
    const RayD line = to_double(ray);
    const double slant = dot(line.direction, axis);
    if (std::abs(slant) < kParallel) {
        return std::nullopt;
    }
    const double along = dot(centre_ - line.origin, axis) / slant;
    if (along < 0.0) {
        return std::nullopt;  // The plane is behind the eye, past its horizon.
    }
    return measure(line.origin + (line.direction * along));
}

std::optional<double> GumballDrag::measure(const Point3& point) const noexcept {
    if (handle_.kind == HandleKind::Rotate) {
        return angle_of(point, centre_, handle_.axis);
    }
    return dot(point - centre_, axis_vector(handle_.axis));
}

std::optional<Transform> GumballDrag::transform_to(double now) const noexcept {
    std::expected<Transform, TransformError> made = Transform::identity();
    switch (handle_.kind) {
        case HandleKind::Move:
            made = Transform::translation(axis_vector(handle_.axis) * (now - begun_));
            break;
        case HandleKind::Rotate:
            // The turn from where the drag began; a turn and the same turn
            // a whole turn more or less are one placement.
            made = Transform::rotation(centre_, axis_vector(handle_.axis), Degrees{now - begun_});
            break;
        case HandleKind::Scale: {
            const double factor = now / begun_;
            if (!(factor >= kLeastScale)) {
                return std::nullopt;
            }
            made = Transform::scale(centre_, factor);
            break;
        }
    }
    if (!made) {
        return std::nullopt;
    }
    return *made;
}

}  // namespace lilivy::core
