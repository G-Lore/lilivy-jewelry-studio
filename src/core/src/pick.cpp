// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/pick.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

#include "clip.hpp"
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
D3 widen(const Vec3f& normal) noexcept {
    return {.x = static_cast<double>(normal.x),
            .y = static_cast<double>(normal.y),
            .z = static_cast<double>(normal.z)};
}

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

/// Where a ray meets a triangle (`a`, `b`, `c`): `distance` along it, and
/// the point's weights `u` on `b` and `v` on `c` (and 1 − u − v on `a`).
struct TriangleHit {
    double distance;
    double u;
    double v;
};

/// Where the ray (origin `origin`, direction `direction`) meets the
/// triangle (`a`, `b`, `c`), if it does in front of its origin: Möller and
/// Trumbore, "Fast, Minimum Storage Ray/Triangle Intersection" (1997), with
/// both sides of the triangle counted.
std::optional<TriangleHit> hit(const D3& origin, const D3& direction, const D3& a, const D3& b,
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
    return TriangleHit{.distance = distance, .u = u, .v = v};
}

/// `vector` at unit length, or none if it has no length to scale.
std::optional<Vector3> unit(const D3& vector) noexcept {
    const double size = std::hypot(vector.x, vector.y, vector.z);
    if (!(size > 0.0) || !std::isfinite(size)) {
        return std::nullopt;
    }
    return Vector3{.x = vector.x / size, .y = vector.y / size, .z = vector.z / size};
}

/// The normal of `mesh` at the point `weights` places on its `triangle`
/// (corners `a`, `b`, `c`): `MeshHit::normal`.
Vector3 normal_at(const Mesh& mesh, const std::array<std::uint32_t, 3>& triangle, const D3& a,
                  const D3& b, const D3& c, const TriangleHit& weights) noexcept {
    const std::size_t count = mesh.normals.size();
    if (std::ranges::all_of(triangle, [count](std::uint32_t index) { return index < count; })) {
        // Every index is below the count of normals, just checked.
        const D3 n0 = widen(mesh.normals[triangle[0]]);
        const D3 n1 = widen(mesh.normals[triangle[1]]);
        const D3 n2 = widen(mesh.normals[triangle[2]]);
        const double w0 = 1.0 - weights.u - weights.v;
        const D3 blended{.x = (w0 * n0.x) + (weights.u * n1.x) + (weights.v * n2.x),
                         .y = (w0 * n0.y) + (weights.u * n1.y) + (weights.v * n2.y),
                         .z = (w0 * n0.z) + (weights.u * n1.z) + (weights.v * n2.z)};
        if (const std::optional<Vector3> smooth = unit(blended)) {
            return *smooth;
        }
    }
    // The triangle has an area (the ray met it), so its own normal has a
    // length: a unit vector, by the right-hand rule of its winding.
    const std::optional<Vector3> flat = unit(cross(b - a, c - a));
    return flat.value_or(Vector3{.x = 0.0, .y = 0.0, .z = 1.0});
}

using detail::Clip;
using detail::Pixel;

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

std::optional<MeshHit> pick_mesh_hit(const Ray& ray, const Mesh& mesh) noexcept {
    const D3 origin = widen(ray.origin);
    const D3 direction = widen(ray.direction);
    const std::size_t count = mesh.positions.size();
    std::optional<TriangleHit> nearest;
    std::size_t nearest_index = 0;
    for (std::size_t index = 0; index < mesh.triangles.size(); ++index) {
        // index < size(): in range, and this loop runs over every triangle
        // of every object.
        const auto& triangle = mesh.triangles[index];
        if (std::ranges::any_of(triangle,
                                [count](std::uint32_t corner) { return corner >= count; })) {
            continue;
        }
        // Every index is below count, just checked: [] cannot read past
        // the end.
        const auto met =
            hit(origin, direction, widen(mesh.positions[triangle[0]]),
                widen(mesh.positions[triangle[1]]), widen(mesh.positions[triangle[2]]));
        if (met && (!nearest || met->distance < nearest->distance)) {
            nearest = met;
            nearest_index = index;
        }
    }
    if (!nearest) {
        return std::nullopt;
    }
    // Only the nearest triangle's corners and normals are read again.
    const auto& triangle = mesh.triangles[nearest_index];
    const D3 a = widen(mesh.positions[triangle[0]]);
    const D3 b = widen(mesh.positions[triangle[1]]);
    const D3 c = widen(mesh.positions[triangle[2]]);
    const double distance = nearest->distance;
    return MeshHit{.distance = static_cast<float>(distance),
                   .triangle = static_cast<std::uint32_t>(nearest_index),
                   .point = Point3{.x = origin.x + (direction.x * distance),
                                   .y = origin.y + (direction.y * distance),
                                   .z = origin.z + (direction.z * distance)},
                   .normal = normal_at(mesh, triangle, a, b, c, *nearest)};
}

std::optional<float> pick_mesh(const Ray& ray, const Mesh& mesh) noexcept {
    const std::optional<MeshHit> met = pick_mesh_hit(ray, mesh);
    if (!met) {
        return std::nullopt;
    }
    return met->distance;
}

float screen_distance(const Polyline& line, const Mat4& view_projection, float width, float height,
                      float x, float y) noexcept {
    using detail::beyond_near;
    using detail::lerp;
    using detail::to_clip;
    const auto to_pixel = [&](const Clip& clip) { return detail::to_pixel(clip, width, height); };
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
