// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/mat.hpp"

#include <cmath>
#include <cstddef>

#include "lilivy/core/vec.hpp"

namespace lilivy::core {

float length(Vec3 vector) noexcept { return std::sqrt(dot(vector, vector)); }

Vec3 normalized(Vec3 vector) noexcept {
    const float size = length(vector);
    if (size == 0.0F) {
        return vector;
    }
    return vector * (1.0F / size);
}

Mat4 operator*(const Mat4& lhs, const Mat4& rhs) noexcept {
    Mat4 result;
    for (std::size_t row = 0; row < Mat4::kOrder; ++row) {
        for (std::size_t column = 0; column < Mat4::kOrder; ++column) {
            float sum = 0.0F;
            for (std::size_t k = 0; k < Mat4::kOrder; ++k) {
                sum += lhs.at(row, k) * rhs.at(k, column);
            }
            result.at(row, column) = sum;
        }
    }
    return result;
}

Mat4 look_at(Vec3 eye, Vec3 target, Vec3 up) noexcept {
    const Vec3 forward = normalized(target - eye);
    const Vec3 side = normalized(cross(forward, up));
    const Vec3 upward = cross(side, forward);

    Mat4 result = Mat4::identity();
    result.at(0, 0) = side.x;
    result.at(0, 1) = side.y;
    result.at(0, 2) = side.z;
    result.at(0, 3) = -dot(side, eye);
    result.at(1, 0) = upward.x;
    result.at(1, 1) = upward.y;
    result.at(1, 2) = upward.z;
    result.at(1, 3) = -dot(upward, eye);
    result.at(2, 0) = -forward.x;
    result.at(2, 1) = -forward.y;
    result.at(2, 2) = -forward.z;
    result.at(2, 3) = dot(forward, eye);
    return result;
}

Mat4 orthographic(float left, float right, float bottom, float top, float z_near,
                  float z_far) noexcept {
    Mat4 result = Mat4::identity();
    result.at(0, 0) = 2 / (right - left);
    result.at(1, 1) = 2 / (top - bottom);
    result.at(2, 2) = -2 / (z_far - z_near);
    result.at(0, 3) = -(right + left) / (right - left);
    result.at(1, 3) = -(top + bottom) / (top - bottom);
    result.at(2, 3) = -(z_far + z_near) / (z_far - z_near);
    return result;
}

Mat4 perspective(float fov_y, float aspect, float z_near, float z_far) noexcept {
    const float focal = 1.0F / std::tan(fov_y / 2);
    Mat4 result;
    result.at(0, 0) = focal / aspect;
    result.at(1, 1) = focal;
    result.at(2, 2) = -(z_far + z_near) / (z_far - z_near);
    result.at(2, 3) = -2 * z_far * z_near / (z_far - z_near);
    result.at(3, 2) = -1.0F;
    return result;
}

Vec3 transform_point(const Mat4& matrix, Vec3 point) noexcept {
    const auto row = [&](std::size_t index) {
        return (matrix.at(index, 0) * point.x) + (matrix.at(index, 1) * point.y) +
               (matrix.at(index, 2) * point.z) + matrix.at(index, 3);
    };
    const float w = row(3);
    return {.x = row(0) / w, .y = row(1) / w, .z = row(2) / w};
}

}  // namespace lilivy::core
