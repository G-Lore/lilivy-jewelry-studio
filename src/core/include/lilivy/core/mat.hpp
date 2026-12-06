// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>

#include "lilivy/core/vec.hpp"

namespace lilivy::core {

/// A 4×4 matrix in single precision, stored column-major: the layout OpenGL
/// takes (`glUniformMatrix4fv` with `transpose` false), so `elements()` goes
/// to the GPU as it is. A default-constructed matrix is all zeros.
///
/// The conventions are OpenGL's: a right-handed eye space looking down −Z,
/// and clip space mapped to normalised device coordinates in [−1, 1] on all
/// three axes, the near plane at −1.
class Mat4 final {
public:
    /// Rows, and columns.
    static constexpr std::size_t kOrder = 4;

    /// The element at `row` and `column`, both below `kOrder`.
    [[nodiscard]] constexpr float at(std::size_t row, std::size_t column) const {
        return elements_.at((column * kOrder) + row);
    }
    constexpr float& at(std::size_t row, std::size_t column) {
        return elements_.at((column * kOrder) + row);
    }

    /// Every element, column by column.
    [[nodiscard]] constexpr const std::array<float, kOrder * kOrder>& elements() const noexcept {
        return elements_;
    }

    [[nodiscard]] static constexpr Mat4 identity() noexcept {
        Mat4 result;
        for (std::size_t index = 0; index < kOrder; ++index) {
            result.at(index, index) = 1.0F;
        }
        return result;
    }

private:
    std::array<float, kOrder * kOrder> elements_{};
};

/// The matrix product: `lhs * rhs` applies `rhs` first.
[[nodiscard]] Mat4 operator*(const Mat4& lhs, const Mat4& rhs) noexcept;

/// The view matrix of an eye at `eye` looking at `target`, with `up` (not
/// parallel to the line of sight) giving the screen's upward direction.
[[nodiscard]] Mat4 look_at(Vec3 eye, Vec3 target, Vec3 up) noexcept;

/// An orthographic projection of the eye-space box [`left`, `right`] ×
/// [`bottom`, `top`] × [−`z_far`, −`z_near`]. `z_near` may be negative: the box
/// then reaches behind the eye.
[[nodiscard]] Mat4 orthographic(float left, float right, float bottom, float top, float z_near,
                                float z_far) noexcept;

/// A perspective projection with the vertical field of view `fov_y`, in
/// radians, the width-to-height ratio `aspect`, and the clip planes at
/// `z_near` and `z_far` in front of the eye (0 < `z_near` < `z_far`).
[[nodiscard]] Mat4 perspective(float fov_y, float aspect, float z_near, float z_far) noexcept;

/// `point` transformed by `matrix` as a point (w = 1), divided by the
/// resulting w. A point on the eye plane of a perspective projection has
/// w = 0 and comes out infinite.
[[nodiscard]] Vec3 transform_point(const Mat4& matrix, Vec3 point) noexcept;

}  // namespace lilivy::core
