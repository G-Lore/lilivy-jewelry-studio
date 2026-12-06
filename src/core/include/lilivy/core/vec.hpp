// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace lilivy::core {

/// A point or a direction in single precision: the working type of the
/// camera, and of the GPU it feeds. Model geometry stays in double precision
/// (`Point3`) until it is drawn.
struct Vec3 {
    float x;
    float y;
    float z;
};

[[nodiscard]] constexpr Vec3 operator+(Vec3 lhs, Vec3 rhs) noexcept {
    return {.x = lhs.x + rhs.x, .y = lhs.y + rhs.y, .z = lhs.z + rhs.z};
}

[[nodiscard]] constexpr Vec3 operator-(Vec3 lhs, Vec3 rhs) noexcept {
    return {.x = lhs.x - rhs.x, .y = lhs.y - rhs.y, .z = lhs.z - rhs.z};
}

[[nodiscard]] constexpr Vec3 operator*(Vec3 vector, float scale) noexcept {
    return {.x = vector.x * scale, .y = vector.y * scale, .z = vector.z * scale};
}

[[nodiscard]] constexpr float dot(Vec3 lhs, Vec3 rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

/// The right-handed cross product.
[[nodiscard]] constexpr Vec3 cross(Vec3 lhs, Vec3 rhs) noexcept {
    return {.x = (lhs.y * rhs.z) - (lhs.z * rhs.y),
            .y = (lhs.z * rhs.x) - (lhs.x * rhs.z),
            .z = (lhs.x * rhs.y) - (lhs.y * rhs.x)};
}

[[nodiscard]] float length(Vec3 vector) noexcept;

/// `vector` scaled to unit length; the zero vector stays zero.
[[nodiscard]] Vec3 normalized(Vec3 vector) noexcept;

}  // namespace lilivy::core
