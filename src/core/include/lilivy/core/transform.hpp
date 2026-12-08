// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>

#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

/// Why a transform could not be made.
enum class TransformError : std::uint8_t {
    NotFinite,         ///< A value given, or the result of a composition, is infinite or NaN.
    NoAxis,            ///< A rotation's axis has no length.
    ScaleNotPositive,  ///< A scale factor is zero or negative.
};

/// A placement of model space: a uniform scale, a rotation and a
/// translation, in any order and number (a similarity that keeps
/// handedness). What the gumball and the `move`, `rotate` and `scale`
/// commands do to the selection.
///
/// Valid by construction: it comes from a factory or a composition, which
/// refuse anything not finite, a rotation about no axis and a scale factor
/// that is not positive. Its matrix is then a positive factor times a
/// rotation, plus a translation, so it maps a solid to a solid of the same
/// shape, and a kernel can apply it exactly (`geometry::transform`).
///
/// Double precision, as model geometry is; `to_matrix` gives the single
/// precision matrix a view draws a preview with.
class Transform final {
public:
    /// The transform that moves nothing.
    [[nodiscard]] static constexpr Transform identity() noexcept { return Transform{}; }

    /// Moves every point by `by`.
    [[nodiscard]] static std::expected<Transform, TransformError> translation(
        const Vector3& by) noexcept;

    /// Turns every point by `angle` about the line through `through` along
    /// `axis` (of any length but none), counter-clockwise seen with `axis`
    /// pointing at the eye (the right-hand rule).
    [[nodiscard]] static std::expected<Transform, TransformError> rotation(const Point3& through,
                                                                           const Vector3& axis,
                                                                           Degrees angle) noexcept;

    /// Scales every point by `factor` about `about`, which stays put.
    [[nodiscard]] static std::expected<Transform, TransformError> scale(const Point3& about,
                                                                        double factor) noexcept;

    /// `first`, then `second`: one transform that does both. Refused if a
    /// value comes out infinite (a scale beyond what a double holds).
    [[nodiscard]] static std::expected<Transform, TransformError> compose(
        const Transform& first, const Transform& second) noexcept;

    /// Where `point` goes.
    [[nodiscard]] Point3 apply(const Point3& point) const noexcept;

    /// What `vector`, a direction or a displacement, becomes: turned and
    /// scaled, never moved.
    [[nodiscard]] Vector3 apply(const Vector3& vector) const noexcept;

    /// The scale factor: how much longer every length becomes.
    [[nodiscard]] double scale_factor() const noexcept { return scale_; }

    /// The element at `row` (below 3) and `column` (below 4) of the 3 × 4
    /// matrix [factor × rotation | translation]: a point (x, y, z) goes to
    /// row · (x, y, z, 1).
    [[nodiscard]] double at(std::size_t row, std::size_t column) const {
        return elements_.at((row * kColumns) + column);
    }

    /// The transform as a 4 × 4 matrix in single precision, for a view to
    /// draw with: `transform_point(to_matrix(), p)` is `apply(p)`, to
    /// single precision.
    [[nodiscard]] Mat4 to_matrix() const noexcept;

private:
    static constexpr std::size_t kRows = 3;
    static constexpr std::size_t kColumns = 4;

    constexpr Transform() noexcept
        : elements_{1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0} {}

    /// Row by row.
    std::array<double, kRows * kColumns> elements_;
    double scale_ = 1.0;
};

}  // namespace lilivy::core
