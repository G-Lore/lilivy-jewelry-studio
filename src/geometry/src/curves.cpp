// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/curves.hpp"

#include <BRepAdaptor_CompCurve.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GCPnts_UniformAbscissa.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <NCollection_HArray1.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <cmath>
#include <cstddef>
#include <expected>
#include <format>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "make_handle.hpp"
#include "shape_access.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

/// `shape` as the wire it is, or the wire of its one edge; none if it is
/// neither.
std::optional<TopoDS_Wire> as_wire(const TopoDS_Shape& shape) {
    switch (shape.ShapeType()) {
        case TopAbs_WIRE:
            return TopoDS::Wire(shape);
        case TopAbs_EDGE:
            return BRepBuilderAPI_MakeWire{TopoDS::Edge(shape)}.Wire();
        default:
            return std::nullopt;
    }
}

/// `edge` as a wire of its own: every curve is a wire.
Shape wire_of(const TopoDS_Edge& edge) {
    return detail::ShapeAccess::wrap(BRepBuilderAPI_MakeWire{edge}.Wire());
}

/// Refuses fewer than 2 points (3 if `closed`), a point that is not finite,
/// and a point within the tolerance of the one before it, or, if `closed`,
/// a last point within it of the first.
std::expected<void, GeometryError> check_run(std::span<const core::Point3> points, bool closed) {
    const std::size_t least = closed ? 3 : 2;
    if (points.size() < least) {
        return detail::fail(GeometryErrorKind::InvalidArgument,
                            std::format("{} curve needs at least {} points, not {}",
                                        closed ? "a closed" : "an open", least, points.size()));
    }
    for (std::size_t index = 0; index < points.size(); ++index) {
        if (auto checked = detail::check_point(std::format("point {}", index + 1), points[index]);
            !checked) {
            return checked;
        }
        if (index > 0) {
            if (auto apart = detail::check_apart(std::format("points {} and {}", index, index + 1),
                                                 points[index - 1], points[index]);
                !apart) {
                return apart;
            }
        }
    }
    if (closed) {
        return detail::check_apart("the last point and the first", points.back(), points.front());
    }
    return {};
}

/// The distance from `point` to the line through `from` and `to`, which
/// must be apart.
double distance_to_line(const core::Point3& point, const core::Point3& from,
                        const core::Point3& to) {
    const gp_Vec along{detail::to_gp(from), detail::to_gp(to)};
    const gp_Vec across{detail::to_gp(from), detail::to_gp(point)};
    return along.Crossed(across).Magnitude() / along.Magnitude();
}

/// The radius of the circle through `a`, `b` and `c`, which must not lie on
/// one line: the product of the sides over twice the cross product.
double circumradius(const core::Point3& a, const core::Point3& b, const core::Point3& c) {
    const gp_Vec ab{detail::to_gp(a), detail::to_gp(b)};
    const gp_Vec ac{detail::to_gp(a), detail::to_gp(c)};
    const gp_Vec bc{detail::to_gp(b), detail::to_gp(c)};
    return ab.Magnitude() * ac.Magnitude() * bc.Magnitude() / ab.Crossed(ac).Magnitude() / 2;
}

}  // namespace

std::expected<Shape, GeometryError> make_line(const core::Point3& from,
                                              const core::Point3& to) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure({detail::check_point("the start", from),
                                                  detail::check_point("the end", to),
                                                  detail::check_apart("the ends", from, to)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        return wire_of(BRepBuilderAPI_MakeEdge{detail::to_gp(from), detail::to_gp(to)}.Edge());
    });
}

std::expected<Shape, GeometryError> make_polyline(std::span<const core::Point3> points,
                                                  bool closed) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = check_run(points, closed); !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        BRepBuilderAPI_MakePolygon polygon;
        for (const core::Point3& point : points) {
            polygon.Add(detail::to_gp(point));
        }
        if (closed) {
            polygon.Close();
        }
        return detail::ShapeAccess::wrap(polygon.Wire());
    });
}

std::expected<Shape, GeometryError> make_circle(const core::Point3& centre,
                                                const core::Vector3& normal,
                                                core::Millimetres radius) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure({detail::check_point("the centre", centre),
                                                  detail::check_length("the radius", radius)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        return detail::to_direction("the normal", normal).transform([&](const gp_Dir& direction) {
            const gp_Circ circle{gp_Ax2{detail::to_gp(centre), direction}, radius.value()};
            return wire_of(BRepBuilderAPI_MakeEdge{circle}.Edge());
        });
    });
}

std::expected<Shape, GeometryError> make_arc(const core::Point3& start, const core::Point3& through,
                                             const core::Point3& end) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure(
                {detail::check_point("the start", start),
                 detail::check_point("the middle", through), detail::check_point("the end", end),
                 detail::check_apart("the start and the middle", start, through),
                 detail::check_apart("the middle and the end", through, end),
                 detail::check_apart("the start and the end", start, end)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        if (distance_to_line(through, start, end) < kModelingTolerance.value()) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                "an arc's three points lie on one line: no circle passes "
                                "through them");
        }
        // Three points all but on one line lie on a vast circle, which the
        // arc may go most of the way round: its radius is a size, held to
        // the extent like any other.
        if (const double radius = circumradius(start, through, end);
            radius > kModelingExtent.value()) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                std::format("an arc's circle may have a radius of {} mm at most, not {}",
                            kModelingExtent.value(), radius));
        }
        const GC_MakeArcOfCircle arc{detail::to_gp(start), detail::to_gp(through),
                                     detail::to_gp(end)};
        if (!arc.IsDone()) {
            return detail::fail(GeometryErrorKind::KernelFailure, "the arc could not be made");
        }
        return wire_of(BRepBuilderAPI_MakeEdge{arc.Value()}.Edge());
    });
}

std::expected<Shape, GeometryError> make_interpolated_curve(std::span<const core::Point3> points,
                                                            bool closed) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = check_run(points, closed); !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        const int count = static_cast<int>(points.size());
        const auto array = detail::make_handle<NCollection_HArray1<gp_Pnt>>(1, count);
        for (int index = 1; index <= count; ++index) {
            array->SetValue(index, detail::to_gp(points[static_cast<std::size_t>(index - 1)]));
        }
        GeomAPI_Interpolate interpolate{array, closed, kModelingTolerance.value()};
        interpolate.Perform();
        if (!interpolate.IsDone()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                "no curve could be fitted through the points");
        }
        return wire_of(BRepBuilderAPI_MakeEdge{interpolate.Curve()}.Edge());
    });
}

std::expected<Shape, GeometryError> make_rectangle(const core::Point3& corner,
                                                   const core::Point3& opposite) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure(
                {detail::check_point("the corner", corner),
                 detail::check_point("the opposite corner", opposite),
                 detail::check_length("the width",
                                      core::Millimetres{std::abs(opposite.x - corner.x)}),
                 detail::check_length("the height",
                                      core::Millimetres{std::abs(opposite.y - corner.y)})});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        if (std::abs(opposite.z - corner.z) >= kModelingTolerance.value()) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                std::format("a rectangle's corners must be at one height, not z "
                                            "{} and {}",
                                            corner.z, opposite.z));
        }
        BRepBuilderAPI_MakePolygon polygon{
            gp_Pnt{corner.x, corner.y, corner.z}, gp_Pnt{opposite.x, corner.y, corner.z},
            gp_Pnt{opposite.x, opposite.y, corner.z}, gp_Pnt{corner.x, opposite.y, corner.z}, true};
        return detail::ShapeAccess::wrap(polygon.Wire());
    });
}

bool is_curve(const Shape& shape) noexcept {
    return detail::guarded([&]() -> std::expected<bool, GeometryError> {
               return as_wire(detail::ShapeAccess::occt(shape)).has_value();
           })
        .value_or(false);
}

std::expected<SampledCurve, GeometryError> sample_curve(const Shape& curve,
                                                        core::Millimetres step) noexcept {
    return detail::guarded([&]() -> std::expected<SampledCurve, GeometryError> {
        if (auto checked = detail::check_length("the step", step); !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        const std::optional<TopoDS_Wire> wire = as_wire(detail::ShapeAccess::occt(curve));
        if (!wire) {
            return detail::fail(GeometryErrorKind::InvalidArgument, "the shape must be a curve");
        }
        const BRepAdaptor_CompCurve adaptor{*wire};
        const double length = GCPnts_AbscissaPoint::Length(adaptor);
        if (!std::isfinite(length) || length <= 0.0) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                "the curve's length could not be measured");
        }
        const double spans = std::ceil(length / step.value());
        if (!(spans < static_cast<double>(kSampleCap))) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                std::format("a step of {} mm along a curve {} mm long needs more than {} points",
                            step.value(), length, kSampleCap));
        }
        // Both ends: one point more than the spans between them.
        const auto count = static_cast<int>(spans) + 1;
        const GCPnts_UniformAbscissa uniform{adaptor, count};
        if (!uniform.IsDone() || uniform.NbPoints() != count) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                "the curve could not be divided evenly");
        }
        SampledCurve sampled{.points = {}, .closed = BRep_Tool::IsClosed(*wire)};
        // A closed curve ends where it starts: that point once.
        const int last = sampled.closed ? count - 1 : count;
        sampled.points.reserve(static_cast<std::size_t>(last));
        for (int index = 1; index <= last; ++index) {
            const gp_Pnt point = adaptor.Value(uniform.Parameter(index));
            sampled.points.push_back({.x = point.X(), .y = point.Y(), .z = point.Z()});
        }
        return sampled;
    });
}

}  // namespace lilivy::geometry
