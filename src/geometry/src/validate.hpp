// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the checks every factory makes before it
// calls the kernel, against the project's tolerance (ADR014), and the
// conversions from core's value types to the kernel's.

#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <cmath>
#include <expected>
#include <initializer_list>

#include "errors.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/tolerance.hpp"

namespace lilivy::geometry::detail {

[[nodiscard]] inline gp_Pnt to_gp(const core::Point3& point) noexcept {
    return gp_Pnt{point.x, point.y, point.z};
}

/// How far apart two points are.
[[nodiscard]] inline double distance(const core::Point3& from, const core::Point3& to) noexcept {
    return std::hypot(to.x - from.x, to.y - from.y, to.z - from.z);
}

/// Refuses a point with a coordinate that is infinite, NaN, or further from
/// 0 than the modeling extent.
[[nodiscard]] inline std::expected<void, GeometryError> check_point(const core::Message& what,
                                                                    const core::Point3& point) {
    const auto within = [](double coordinate) {
        return std::isfinite(coordinate) && std::abs(coordinate) <= kModelingExtent.value();
    };
    if (within(point.x) && within(point.y) && within(point.z)) {
        return {};
    }
    return fail(GeometryErrorKind::InvalidArgument,
                core::marked("Message",
                             "%1 must have finite coordinates within %2 mm of 0, not (%3, %4, %5)"),
                what, kModelingExtent.value(), point.x, point.y, point.z);
}

/// Refuses a length that is not finite, is shorter than the modeling
/// tolerance (no length at all, to the project) or is longer than the
/// modeling extent.
[[nodiscard]] inline std::expected<void, GeometryError> check_length(const core::Message& what,
                                                                     core::Millimetres length) {
    if (std::isfinite(length.value()) && length >= kModelingTolerance &&
        length <= kModelingExtent) {
        return {};
    }
    return fail(GeometryErrorKind::InvalidArgument,
                core::marked("Message", "%1 must be from %2 mm to %3 mm, not %4"), what,
                kModelingTolerance.value(), kModelingExtent.value(), length.value());
}

/// Refuses a deflection that is not positive and finite, or that is below
/// the floor (ADR014): every operation that meshes a shape takes this one.
[[nodiscard]] inline std::expected<void, GeometryError> check_deflection(
    core::Millimetres deflection) {
    if (!is_positive_length(deflection)) {
        return not_positive(core::phrase("Message", "the deflection"), deflection);
    }
    if (deflection < kDeflectionFloor) {
        return fail(GeometryErrorKind::InvalidArgument,
                    core::marked("Message", "the deflection must be at least %1 mm, not %2"),
                    kDeflectionFloor.value(), deflection.value());
    }
    return {};
}

/// Refuses an angular deflection that is not finite, below the floor or above
/// 90 degrees, for the operations whose caller chooses one.
[[nodiscard]] inline std::expected<void, GeometryError> check_angular_deflection(
    core::Degrees angle) {
    constexpr double kMaxAngle = 90.0;
    if (std::isfinite(angle.value()) && angle >= kAngularDeflectionFloor &&
        angle.value() <= kMaxAngle) {
        return {};
    }
    return fail(
        GeometryErrorKind::InvalidArgument,
        core::marked("Message", "the angular deflection must be from %1 to %2 degrees, not %3"),
        kAngularDeflectionFloor.value(), kMaxAngle, angle.value());
}

/// Refuses two points closer than the modeling tolerance: the same point.
[[nodiscard]] inline std::expected<void, GeometryError> check_apart(const core::Message& what,
                                                                    const core::Point3& from,
                                                                    const core::Point3& to) {
    if (distance(from, to) >= kModelingTolerance.value()) {
        return {};
    }
    return fail(GeometryErrorKind::InvalidArgument,
                core::marked("Message", "%1 are the same point, (%2, %3, %4)"), what, from.x,
                from.y, from.z);
}

/// The first of `checks` that failed, or success if none did.
[[nodiscard]] inline std::expected<void, GeometryError> first_failure(
    std::initializer_list<std::expected<void, GeometryError>> checks) {
    const auto* const failed = std::ranges::find_if(
        checks, [](const std::expected<void, GeometryError>& check) { return !check; });
    if (failed == checks.end()) {
        return {};
    }
    return std::unexpected{failed->error()};
}

/// `vector` as a kernel direction; refused if it is not finite or shorter
/// than the modeling tolerance, which has no direction to speak of.
[[nodiscard]] inline std::expected<gp_Dir, GeometryError> to_direction(
    const core::Message& what, const core::Vector3& vector) {
    const double length = std::hypot(vector.x, vector.y, vector.z);
    if (!std::isfinite(length) || length < kModelingTolerance.value()) {
        return fail(GeometryErrorKind::InvalidArgument,
                    core::marked("Message", "%1 must be a finite direction, not (%2, %3, %4)"),
                    what, vector.x, vector.y, vector.z);
    }
    return gp_Dir{vector.x / length, vector.y / length, vector.z / length};
}

}  // namespace lilivy::geometry::detail
