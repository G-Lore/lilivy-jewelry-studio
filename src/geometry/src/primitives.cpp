// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/primitives.hpp"

#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <gp_Ax2.hxx>

#include <cmath>
#include <expected>
#include <utility>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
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
    return detail::to_direction(core::phrase("Message", "the axis"), axis)
        .transform([&origin](const gp_Dir& direction) {
            return gp_Ax2{detail::to_gp(origin), direction};
        });
}

/// Refuses a cone radius that is neither exactly 0 nor a length.
std::expected<void, GeometryError> check_cone_radius(core::TextFor<0> what,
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
        if (auto checked = detail::first_failure(
                {detail::check_point(core::phrase("Message", "the centre"), centre),
                 detail::check_length(core::phrase("Message", "the radius"), radius)});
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
        if (auto checked = detail::first_failure(
                {detail::check_point(core::phrase("Message", "the base"), base),
                 detail::check_length(core::phrase("Message", "the radius"), radius),
                 detail::check_length(core::phrase("Message", "the height"), height)});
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
        if (auto checked = detail::first_failure(
                {detail::check_point(core::phrase("Message", "the base"), base),
                 check_cone_radius(core::phrase("Message", "the base radius"), base_radius),
                 check_cone_radius(core::phrase("Message", "the top radius"), top_radius),
                 detail::check_length(core::phrase("Message", "the height"), height)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        if (base_radius.value() == 0.0 && top_radius.value() == 0.0) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message", "a cone needs a radius above 0 at one end at least"));
        }
        if (std::abs(base_radius.value() - top_radius.value()) < kModelingTolerance.value()) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message",
                                             "a cone's radii must differ, not both be %1 mm: "
                                             "that is a cylinder"),
                                base_radius.value());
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
        if (auto checked = detail::first_failure(
                {detail::check_point(core::phrase("Message", "the centre"), centre),
                 detail::check_length(core::phrase("Message", "the major radius"), major),
                 detail::check_length(core::phrase("Message", "the minor radius"), minor)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        // Within the tolerance of the major, the tube all but touches itself
        // at the axis.
        if (major.value() - minor.value() < kModelingTolerance.value()) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message",
                                             "a torus's minor radius (%1 mm) must be smaller than "
                                             "its major radius (%2 mm) by %3 mm at least"),
                                minor.value(), major.value(), kModelingTolerance.value());
        }
        return frame(centre, axis).transform([&](const gp_Ax2& placed) {
            BRepPrimAPI_MakeTorus maker{placed, major.value(), minor.value()};
            return detail::ShapeAccess::wrap(maker.Solid());
        });
    });
}

}  // namespace lilivy::geometry
