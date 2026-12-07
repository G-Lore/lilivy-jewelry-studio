// SPDX-License-Identifier: GPL-3.0-or-later
// Clip-space helpers shared by the screen-space measures of pick.cpp and
// snap.cpp: internal to the core library.
#pragma once

#include <cstddef>
#include <optional>

#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"

namespace lilivy::core::detail {

/// A point in clip space: the result of a matrix on a point, before the
/// division by `w`.
struct Clip {
    float x;
    float y;
    float z;
    float w;
};

/// How far in front of the near clip plane `point` lies, in clip units:
/// OpenGL's near plane is z = −w, so this is negative nearer.
[[nodiscard]] inline float beyond_near(const Clip& point) noexcept { return point.z + point.w; }

[[nodiscard]] inline Clip to_clip(const Mat4& matrix, const Point3& point) noexcept {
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
[[nodiscard]] inline Clip lerp(const Clip& from, const Clip& to, float along) noexcept {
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

/// Where `clip` lands in a view `width` × `height` pixels; none if it lies
/// on or behind the eye plane, where it cannot be divided by its `w`.
[[nodiscard]] inline std::optional<Pixel> to_pixel(const Clip& clip, float width,
                                                   float height) noexcept {
    // A point with w at or below this cannot be divided by it: on or behind
    // the eye plane, which a near plane in front of the eye already cuts.
    constexpr float kMinW = 1e-6F;
    if (!(clip.w > kMinW)) {
        return std::nullopt;
    }
    return Pixel{.x = ((clip.x / clip.w) + 1.0F) / 2 * width,
                 .y = (1.0F - (clip.y / clip.w)) / 2 * height};
}

}  // namespace lilivy::core::detail
