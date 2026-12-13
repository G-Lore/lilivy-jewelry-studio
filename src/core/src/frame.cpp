// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/frame.hpp"

#include <algorithm>
#include <cmath>
#include <expected>
#include <numbers>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

namespace {

/// How short, against the hint's own length, the hint's part across the
/// normal may be before the hint counts as along the normal.
constexpr double kAlongNormal = 1e-9;

/// Degrees in half a turn, which is π radians.
constexpr double kHalfTurn = 180.0;

bool finite(const Vector3& vector) noexcept {
    return std::isfinite(vector.x) && std::isfinite(vector.y) && std::isfinite(vector.z);
}

double dot(const Vector3& lhs, const Vector3& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

Vector3 cross(const Vector3& lhs, const Vector3& rhs) noexcept {
    return {.x = (lhs.y * rhs.z) - (lhs.z * rhs.y),
            .y = (lhs.z * rhs.x) - (lhs.x * rhs.z),
            .z = (lhs.x * rhs.y) - (lhs.y * rhs.x)};
}

/// `vector` divided by `by`, component by component: the reciprocal of a
/// subnormal length would overflow to infinity.
Vector3 divided(const Vector3& vector, double by) noexcept {
    return {.x = vector.x / by, .y = vector.y / by, .z = vector.z / by};
}

/// `vector` less its part along the unit vector `axis`.
Vector3 without(const Vector3& vector, const Vector3& axis) noexcept {
    const double along = dot(vector, axis);
    return {.x = vector.x - (along * axis.x),
            .y = vector.y - (along * axis.y),
            .z = vector.z - (along * axis.z)};
}

double norm(const Vector3& vector) noexcept { return std::hypot(vector.x, vector.y, vector.z); }

/// `vector` scaled by the power of two that brings its largest component
/// between 1 and 2: the same direction, exactly, but a length `hypot` and
/// a division round to full precision. A subnormal's few significant bits
/// would otherwise leave a unit vector a ten-thousandth off unit length,
/// and a component near the largest double would overflow the length.
/// The zero vector stays zero.
Vector3 rescaled(const Vector3& vector) noexcept {
    const double largest = std::max({std::abs(vector.x), std::abs(vector.y), std::abs(vector.z)});
    if (largest == 0.0) {
        return vector;
    }
    const int exponent = -std::ilogb(largest);
    return {.x = std::scalbn(vector.x, exponent),
            .y = std::scalbn(vector.y, exponent),
            .z = std::scalbn(vector.z, exponent)};
}

}  // namespace

std::expected<Frame, FrameError> Frame::make(const Point3& origin, const Vector3& normal,
                                             const Vector3& x_hint) noexcept {
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z) ||
        !finite(normal) || !finite(x_hint)) {
        return std::unexpected{FrameError::NotFinite};
    }
    const Vector3 along_z = rescaled(normal);
    const Vector3 hint = rescaled(x_hint);
    const double normal_length = norm(along_z);
    const double hint_length = norm(hint);
    if (normal_length == 0.0) {
        return std::unexpected{FrameError::NoNormal};
    }
    const Vector3 unit_z = divided(along_z, normal_length);
    // The hint less its part along z (Gram–Schmidt).
    const Vector3 across = without(hint, unit_z);
    const double across_length = norm(across);
    if (!(across_length > kAlongNormal * hint_length)) {
        return std::unexpected{FrameError::HintAlongNormal};
    }
    // Once more: the first pass leaves the rounding of the hint's whole
    // length along z, which is large against a short part across it.
    const Vector3 square = without(divided(across, across_length), unit_z);
    const Vector3 unit_x = divided(square, norm(square));
    return Frame{origin, unit_x, cross(unit_z, unit_x), unit_z};
}

std::expected<Frame, FrameError> Frame::on_surface(const Point3& point, const Vector3& normal,
                                                   Millimetres depth, const Vector3& x_hint,
                                                   Degrees angle) noexcept {
    if (!std::isfinite(depth.value()) || !std::isfinite(angle.value())) {
        return std::unexpected{FrameError::NotFinite};
    }
    // The axes at the point, before the turn and the sinking.
    const auto upright = make(point, normal, x_hint);
    if (!upright) {
        return upright;
    }
    const Vector3& unit_z = upright->z();
    const double radians = angle.value() * std::numbers::pi / kHalfTurn;
    const double cosine = std::cos(radians);
    const double sine = std::sin(radians);
    const Vector3& x0 = upright->x();
    const Vector3& y0 = upright->y();
    const Vector3 unit_x{.x = (cosine * x0.x) + (sine * y0.x),
                         .y = (cosine * x0.y) + (sine * y0.y),
                         .z = (cosine * x0.z) + (sine * y0.z)};
    const double sink = depth.value();
    const Point3 girdle{.x = point.x - (sink * unit_z.x),
                        .y = point.y - (sink * unit_z.y),
                        .z = point.z - (sink * unit_z.z)};
    if (!std::isfinite(girdle.x) || !std::isfinite(girdle.y) || !std::isfinite(girdle.z)) {
        return std::unexpected{FrameError::NotFinite};
    }
    return Frame{girdle, unit_x, cross(unit_z, unit_x), unit_z};
}

Point3 Frame::place(const Point3& local) const noexcept {
    return {.x = origin_.x + (local.x * x_.x) + (local.y * y_.x) + (local.z * z_.x),
            .y = origin_.y + (local.x * x_.y) + (local.y * y_.y) + (local.z * z_.y),
            .z = origin_.z + (local.x * x_.z) + (local.y * y_.z) + (local.z * z_.z)};
}

}  // namespace lilivy::core
