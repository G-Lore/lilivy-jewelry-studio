// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/pick.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/wireframe.hpp"

namespace lilivy::core {
namespace {

/// A world-space vector in double precision, for the intersection's
/// arithmetic: the mesh is in double, and the ray's floats widen exactly.
struct D3 {
    double x;
    double y;
    double z;
};

D3 widen(Vec3 vector) noexcept {
    return {.x = static_cast<double>(vector.x),
            .y = static_cast<double>(vector.y),
            .z = static_cast<double>(vector.z)};
}
D3 widen(const Point3& point) noexcept { return {.x = point.x, .y = point.y, .z = point.z}; }

D3 operator-(const D3& lhs, const D3& rhs) noexcept {
    return {.x = lhs.x - rhs.x, .y = lhs.y - rhs.y, .z = lhs.z - rhs.z};
}

double dot(const D3& lhs, const D3& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

D3 cross(const D3& lhs, const D3& rhs) noexcept {
    return {.x = (lhs.y * rhs.z) - (lhs.z * rhs.y),
            .y = (lhs.z * rhs.x) - (lhs.x * rhs.z),
            .z = (lhs.x * rhs.y) - (lhs.y * rhs.x)};
}

/// Below this, a determinant counts as zero: the ray runs along the
/// triangle's plane, or the triangle has no area.
constexpr double kParallel = 1e-12;

/// The distance along `ray` (origin `origin`, direction `direction`) to the
/// triangle (`a`, `b`, `c`), if the ray meets it in front of its origin:
/// Möller and Trumbore, "Fast, Minimum Storage Ray/Triangle Intersection"
/// (1997), with both sides of the triangle counted.
std::optional<double> hit(const D3& origin, const D3& direction, const D3& a, const D3& b,
                          const D3& c) noexcept {
    const D3 edge1 = b - a;
    const D3 edge2 = c - a;
    const D3 p = cross(direction, edge2);
    const double determinant = dot(edge1, p);
    if (std::abs(determinant) < kParallel) {
        return std::nullopt;
    }
    const double inverse = 1.0 / determinant;
    const D3 to_origin = origin - a;
    const double u = dot(to_origin, p) * inverse;
    if (u < 0.0 || u > 1.0) {
        return std::nullopt;
    }
    const D3 q = cross(to_origin, edge1);
    const double v = dot(direction, q) * inverse;
    if (v < 0.0 || u + v > 1.0) {
        return std::nullopt;
    }
    const double distance = dot(edge2, q) * inverse;
    if (distance <= 0.0) {
        return std::nullopt;
    }
    return distance;
}

/// A point in clip space: the result of `matrix` on a point, before the
/// division by `w`.
struct Clip {
    float x;
    float y;
    float z;
    float w;
};

/// How far in front of the near clip plane `point` lies, in clip units:
/// OpenGL's near plane is z = −w, so this is negative nearer.
float beyond_near(const Clip& point) noexcept { return point.z + point.w; }

Clip to_clip(const Mat4& matrix, const Point3& point) noexcept {
    const auto px = static_cast<float>(point.x);
    const auto py = static_cast<float>(point.y);
    const auto pz = static_cast<float>(point.z);
    const auto row = [&](std::size_t index) {
        return (matrix.at(index, 0) * px) + (matrix.at(index, 1) * py) +
               (matrix.at(index, 2) * pz) + matrix.at(index, 3);
    };
    return {.x = row(0), .y = row(1), .z = row(2), .w = row(3)};
}

/// The point `along` of the way from `from` to `to`: clip space is where a
/// segment stays a segment, so the near plane cuts it there exactly.
Clip lerp(const Clip& from, const Clip& to, float along) noexcept {
    return {.x = from.x + ((to.x - from.x) * along),
            .y = from.y + ((to.y - from.y) * along),
            .z = from.z + ((to.z - from.z) * along),
            .w = from.w + ((to.w - from.w) * along)};
}

/// A point on the screen, in pixels from the top-left corner.
struct Pixel {
    float x;
    float y;
};

/// The distance from `point` to the segment from `from` to `to`.
float segment_distance(Pixel point, Pixel from, Pixel to) noexcept {
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float squared = (dx * dx) + (dy * dy);
    float along = 0.0F;
    if (squared > 0.0F) {
        along = std::clamp((((point.x - from.x) * dx) + ((point.y - from.y) * dy)) / squared, 0.0F,
                           1.0F);
    }
    return std::hypot(point.x - (from.x + (along * dx)), point.y - (from.y + (along * dy)));
}

}  // namespace

std::optional<float> pick_mesh(const Ray& ray, const Mesh& mesh) noexcept {
    const D3 origin = widen(ray.origin);
    const D3 direction = widen(ray.direction);
    const std::size_t count = mesh.positions.size();
    std::optional<double> nearest;
    for (const auto& triangle : mesh.triangles) {
        if (std::ranges::any_of(triangle,
                                [count](std::uint32_t index) { return index >= count; })) {
            continue;
        }
        // Every index is below count, just checked: [] cannot read past
        // the end, and this loop runs over every triangle of every object.
        const auto distance =
            hit(origin, direction, widen(mesh.positions[triangle[0]]),
                widen(mesh.positions[triangle[1]]), widen(mesh.positions[triangle[2]]));
        if (distance && (!nearest || *distance < *nearest)) {
            nearest = distance;
        }
    }
    if (!nearest) {
        return std::nullopt;
    }
    return static_cast<float>(*nearest);
}

float screen_distance(const Polyline& line, const Mat4& view_projection, float width, float height,
                      float x, float y) noexcept {
    // A point with w at or below this cannot be divided by it: on or behind
    // the eye plane, which a near plane in front of the eye already cuts.
    constexpr float kMinW = 1e-6F;
    const auto to_pixel = [&](const Clip& clip) -> std::optional<Pixel> {
        if (!(clip.w > kMinW)) {
            return std::nullopt;
        }
        return Pixel{.x = ((clip.x / clip.w) + 1.0F) / 2 * width,
                     .y = (1.0F - (clip.y / clip.w)) / 2 * height};
    };
    float nearest = std::numeric_limits<float>::infinity();
    const Pixel cursor{.x = x, .y = y};
    for (std::size_t index = 1; index < line.points.size(); ++index) {
        // 1 <= index < size(): both reads are in range.
        Clip from = to_clip(view_projection, line.points[index - 1]);
        Clip to = to_clip(view_projection, line.points[index]);
        const float from_beyond = beyond_near(from);
        const float to_beyond = beyond_near(to);
        // Not `<`: a NaN leaves the segment out too.
        if (!(from_beyond >= 0.0F) && !(to_beyond >= 0.0F)) {
            continue;
        }
        // What the view draws of a segment that crosses the near plane is
        // the part beyond it.
        if (!(from_beyond >= 0.0F)) {
            from = lerp(from, to, from_beyond / (from_beyond - to_beyond));
        } else if (!(to_beyond >= 0.0F)) {
            to = lerp(from, to, from_beyond / (from_beyond - to_beyond));
        }
        const std::optional<Pixel> start = to_pixel(from);
        const std::optional<Pixel> end = to_pixel(to);
        if (start && end) {
            nearest = std::min(nearest, segment_distance(cursor, *start, *end));
        }
    }
    return nearest;
}

}  // namespace lilivy::core
