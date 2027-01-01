// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/shape.hpp"

#include <BRepBuilderAPI_Copy.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <NCollection_IndexedMap.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopAbs_State.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <cstddef>
#include <expected>
#include <memory>
#include <span>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"
#include "topology.hpp"

namespace lilivy::geometry {

Shape::Shape(std::shared_ptr<const Impl> impl) noexcept : impl_{std::move(impl)} {}

namespace {

/// The relative error the kernel's adaptive integration is held to. Its
/// fixed Gauss rule is exact on planar faces but not on a spline surface:
/// it measures an oval cabochon, a stretched sphere, 1 % too large.
constexpr double kVolumePrecision = 1e-9;

}  // namespace

std::expected<std::vector<bool>, GeometryError> points_inside(
    const Shape& shape, std::span<const core::Point3> points) noexcept {
    return points_inside(shape, points, Interrupt::never());
}

std::expected<std::vector<bool>, GeometryError> points_inside(const Shape& shape,
                                                              std::span<const core::Point3> points,
                                                              const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<std::vector<bool>, GeometryError> {
        std::vector<bool> inside(points.size(), false);
        for (TopExp_Explorer solid{detail::ShapeAccess::occt(shape), TopAbs_SOLID}; solid.More();
             solid.Next()) {
            BRepClass3d_SolidClassifier classifier{solid.Current()};
            for (std::size_t at = 0; at < points.size(); ++at) {
                if (interrupt.stopped()) {
                    return detail::fail(
                        GeometryErrorKind::Cancelled,
                        core::phrase("Message", "looking for points in the metal was cancelled"));
                }
                const core::Point3& point = points[at];
                classifier.Perform(gp_Pnt{point.x, point.y, point.z}, kModelingTolerance.value());
                inside[at] = inside[at] || classifier.State() == TopAbs_IN;
            }
        }
        return inside;
    });
}

std::expected<double, GeometryError> volume(const Shape& shape) noexcept {
    return detail::guarded([&]() -> std::expected<double, GeometryError> {
        GProp_GProps properties;
        BRepGProp::VolumeProperties(detail::ShapeAccess::occt(shape), properties, kVolumePrecision);
        // The kernel signs the volume by orientation: a reversed solid,
        // inside out, measures negative. What it encloses is the same.
        return std::abs(properties.Mass());
    });
}

std::expected<Shape, GeometryError> isolated(const Shape& shape) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        // The geometry copied too, and no mesh: no surface or curve, and
        // no triangle, is reachable from both.
        BRepBuilderAPI_Copy copy{detail::ShapeAccess::occt(shape), true, false};
        return detail::ShapeAccess::wrap(copy.Shape());
    });
}

bool is_solids(const Shape& shape) noexcept {
    return detail::guarded([&]() -> std::expected<bool, GeometryError> {
               return detail::is_solids(detail::ShapeAccess::occt(shape));
           })
        .value_or(false);
}

std::size_t solid_count(const Shape& shape) noexcept {
    return detail::guarded([&]() -> std::expected<std::size_t, GeometryError> {
               NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> solids;
               TopExp::MapShapes(detail::ShapeAccess::occt(shape), TopAbs_SOLID, solids);
               return static_cast<std::size_t>(solids.Extent());
           })
        .value_or(0);
}

}  // namespace lilivy::geometry
