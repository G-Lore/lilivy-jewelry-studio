// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/primitives.hpp"

#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <gp_Ax2.hxx>

#include <cmath>
#include <expected>
#include <format>
#include <string_view>
#include <utility>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

/// The frame a primitive stands in: its origin at `origin`, its Z along
/// `axis`.
std::expected<gp_Ax2, GeometryError> frame(const core::Point3& origin, const core::Vector3& axis) {
    return detail::to_direction("the axis", axis).transform([&origin](const gp_Dir& direction) {
        return gp_Ax2{detail::to_gp(origin), direction};
    });
}

/// Refuses a cone radius that is neither exactly 0 nor a length.
std::expected<void, GeometryError> check_cone_radius(std::string_view what,
                                                     core::Millimetres radius) {
    if (radius.value() == 0.0) {
        return {};
    }
    return detail::check_length(what, radius);
}

}  // namespace

std::expected<Shape, GeometryError> make_sphere(const core::Point3& centre,
                                                core::Millimetres radius) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure({detail::check_point("the centre", centre),
                                                  detail::check_length("the radius", radius)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        BRepPrimAPI_MakeSphere maker{detail::to_gp(centre), radius.value()};
        return detail::ShapeAccess::wrap(maker.Solid());
    });
}

std::expected<Shape, GeometryError> make_cylinder(const core::Point3& base,
                                                  const core::Vector3& axis,
                                                  core::Millimetres radius,
                                                  core::Millimetres height) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure({detail::check_point("the base", base),
                                                  detail::check_length("the radius", radius),
                                                  detail::check_length("the height", height)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        return frame(base, axis).transform([&](const gp_Ax2& placed) {
            BRepPrimAPI_MakeCylinder maker{placed, radius.value(), height.value()};
            return detail::ShapeAccess::wrap(maker.Solid());
        });
    });
}

std::expected<Shape, GeometryError> make_cone(const core::Point3& base, const core::Vector3& axis,
                                              core::Millimetres base_radius,
                                              core::Millimetres top_radius,
                                              core::Millimetres height) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure({detail::check_point("the base", base),
                                                  check_cone_radius("the base radius", base_radius),
                                                  check_cone_radius("the top radius", top_radius),
                                                  detail::check_length("the height", height)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        if (base_radius.value() == 0.0 && top_radius.value() == 0.0) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                "a cone needs a radius above 0 at one end at least");
        }
        if (std::abs(base_radius.value() - top_radius.value()) < kModelingTolerance.value()) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                std::format("a cone's radii must differ, not both be {} mm: "
                                            "that is a cylinder",
                                            base_radius.value()));
        }
        return frame(base, axis).transform([&](const gp_Ax2& placed) {
            BRepPrimAPI_MakeCone maker{placed, base_radius.value(), top_radius.value(),
                                       height.value()};
            return detail::ShapeAccess::wrap(maker.Solid());
        });
    });
}

std::expected<Shape, GeometryError> make_torus(const core::Point3& centre,
                                               const core::Vector3& axis, core::Millimetres major,
                                               core::Millimetres minor) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure({detail::check_point("the centre", centre),
                                                  detail::check_length("the major radius", major),
                                                  detail::check_length("the minor radius", minor)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        // Within the tolerance of the major, the tube all but touches itself
        // at the axis.
        if (major.value() - minor.value() < kModelingTolerance.value()) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                std::format("a torus's minor radius ({} mm) must be smaller than "
                            "its major radius ({} mm) by {} mm at least",
                            minor.value(), major.value(), kModelingTolerance.value()));
        }
        return frame(centre, axis).transform([&](const gp_Ax2& placed) {
            BRepPrimAPI_MakeTorus maker{placed, major.value(), minor.value()};
            return detail::ShapeAccess::wrap(maker.Solid());
        });
    });
}

}  // namespace lilivy::geometry
