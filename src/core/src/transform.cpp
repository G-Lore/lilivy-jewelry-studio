// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/transform.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <expected>
#include <numbers>

#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

bool finite(const Vector3& vector) noexcept {
    return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z);
}

bool finite(const Point3& point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

}  // namespace

std::expected<Transform, TransformError> Transform::translation(const Vector3& by) noexcept {
    if (!finite(by)) {
        return std::unexpected{TransformError::NotFinite};
    }
    Transform result;
    result.elements_.at(3) = by.x;
    result.elements_.at(kColumns + 3) = by.y;
    result.elements_.at((2 * kColumns) + 3) = by.z;
    return result;
}

std::expected<Transform, TransformError> Transform::rotation(const Point3& through,
                                                             const Vector3& axis,
                                                             Degrees angle) noexcept {
    if (!finite(through) || !finite(axis) || !std::isfinite(angle.value())) {
        return std::unexpected{TransformError::NotFinite};
    }
    const double norm = std::hypot(axis.x, axis.y, axis.z);
    if (!std::isfinite(norm)) {
        return std::unexpected{TransformError::NotFinite};
    }
    if (norm == 0.0) {
        return std::unexpected{TransformError::NoAxis};
    }
    const double x = axis.x / norm;
    const double y = axis.y / norm;
    const double z = axis.z / norm;
    constexpr double kHalfTurn = 180.0;
    const double radians = angle.value() * std::numbers::pi / kHalfTurn;
    const double cosine = std::cos(radians);
    const double sine = std::sin(radians);
    const double versine = 1.0 - cosine;
    // Rodrigues' rotation matrix, row by row.
    const std::array<double, 9> rotation{
        cosine + (x * x * versine),     (x * y * versine) - (z * sine),
        (x * z * versine) + (y * sine), (y * x * versine) + (z * sine),
        cosine + (y * y * versine),     (y * z * versine) - (x * sine),
        (z * x * versine) - (y * sine), (z * y * versine) + (x * sine),
        cosine + (z * z * versine)};
    Transform result;
    const std::array<double, 3> centre{through.x, through.y, through.z};
    for (std::size_t row = 0; row < kRows; ++row) {
        double moved = 0.0;
        for (std::size_t column = 0; column < kRows; ++column) {
            const double element = rotation.at((row * kRows) + column);
            result.elements_.at((row * kColumns) + column) = element;
            moved += element * centre.at(column);
        }
        // p' = R (p - c) + c = R p + (c - R c).
        result.elements_.at((row * kColumns) + 3) = centre.at(row) - moved;
    }
    return result;
}

std::expected<Transform, TransformError> Transform::scale(const Point3& about,
                                                          double factor) noexcept {
    if (!finite(about) || !std::isfinite(factor)) {
        return std::unexpected{TransformError::NotFinite};
    }
    if (factor <= 0.0) {
        return std::unexpected{TransformError::ScaleNotPositive};
    }
    Transform result;
    const std::array<double, 3> centre{about.x, about.y, about.z};
    for (std::size_t row = 0; row < kRows; ++row) {
        result.elements_.at((row * kColumns) + row) = factor;
        // p' = f (p - c) + c.
        result.elements_.at((row * kColumns) + 3) = centre.at(row) * (1.0 - factor);
    }
    result.scale_ = factor;
    return result;
}

std::expected<Transform, TransformError> Transform::compose(const Transform& first,
                                                            const Transform& second) noexcept {
    // second · first, as 4 × 4 matrices whose last row is (0, 0, 0, 1).
    Transform result;
    for (std::size_t row = 0; row < kRows; ++row) {
        for (std::size_t column = 0; column < kColumns; ++column) {
            double sum = column == 3 ? second.at(row, 3) : 0.0;
            for (std::size_t inner = 0; inner < kRows; ++inner) {
                sum += second.at(row, inner) * first.at(inner, column);
            }
            result.elements_.at((row * kColumns) + column) = sum;
        }
    }
    result.scale_ = first.scale_ * second.scale_;
    const bool all_finite =
        std::isfinite(result.scale_) && result.scale_ > 0.0 &&
        std::ranges::all_of(result.elements_, [](double value) { return std::isfinite(value); });
    if (!all_finite) {
        return std::unexpected{TransformError::NotFinite};
    }
    return result;
}

Point3 Transform::apply(const Point3& point) const noexcept {
    const auto row = [this, &point](std::size_t index) {
        const std::size_t start = index * kColumns;
        return (elements_.at(start) * point.x) + (elements_.at(start + 1) * point.y) +
               (elements_.at(start + 2) * point.z) + elements_.at(start + 3);
    };
    return {.x = row(0), .y = row(1), .z = row(2)};
}

Vector3 Transform::apply(const Vector3& vector) const noexcept {
    const auto row = [this, &vector](std::size_t index) {
        const std::size_t start = index * kColumns;
        return (elements_.at(start) * vector.x) + (elements_.at(start + 1) * vector.y) +
               (elements_.at(start + 2) * vector.z);
    };
    return {.x = row(0), .y = row(1), .z = row(2)};
}

Mat4 Transform::to_matrix() const noexcept {
    Mat4 result = Mat4::identity();
    for (std::size_t row = 0; row < kRows; ++row) {
        for (std::size_t column = 0; column < kColumns; ++column) {
            result.at(row, column) = static_cast<float>(at(row, column));
        }
    }
    return result;
}

}  // namespace lilivy::core
