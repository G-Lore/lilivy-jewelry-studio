// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/curves.hpp"

#include <BRepAdaptor_CompCurve.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GCPnts_TangentialDeflection.hxx>
#include <GCPnts_UniformAbscissa.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <NCollection_HArray1.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <expected>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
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

/// How far apart in its turn, at most, `plane_outline` puts two points
/// of a curved edge: 5 degrees.
constexpr double kOutlineAngle = 5.0 * std::numbers::pi / 180.0;

/// The fewest points an outline that encloses an area has.
constexpr std::size_t kLeastOutline = 3;

/// The cosine of the angle within which a plane's normal is so near X
/// that its x is taken from Y: about 26 degrees.
constexpr double kNearlyAlongX = 0.9;

/// The points of `wire`'s edges in order, each edge followed to
/// `kOutlineDeflection` and `kOutlineAngle`, each joint once.
std::expected<std::vector<core::Point3>, GeometryError> outline_points(const TopoDS_Wire& wire) {
    std::vector<core::Point3> points;
    for (BRepTools_WireExplorer edges{wire}; edges.More(); edges.Next()) {
        const BRepAdaptor_Curve adaptor{edges.Current()};
        const GCPnts_TangentialDeflection along{adaptor, kOutlineAngle, kOutlineDeflection.value()};
        if (along.NbPoints() < 2) {
            return detail::fail(
                GeometryErrorKind::KernelFailure,
                core::marked("Message", "an edge of the region could not be followed"));
        }
        std::vector<core::Point3> edge;
        edge.reserve(static_cast<std::size_t>(along.NbPoints()));
        for (int index = 1; index <= along.NbPoints(); ++index) {
            const gp_Pnt point = along.Value(index);
            edge.push_back({.x = point.X(), .y = point.Y(), .z = point.Z()});
        }
        // The adaptor runs the curve's own way; a reversed edge runs back.
        if (edges.Current().Orientation() == TopAbs_REVERSED) {
            std::ranges::reverse(edge);
        }
        // Each edge after the first starts where the one before ended.
        const auto skip = static_cast<std::ptrdiff_t>(points.empty() ? 0 : 1);
        points.insert(points.end(), edge.begin() + skip, edge.end());
    }
    return points;
}

/// The normal of the closed polygon `points` by Newell's method: about
/// the side it runs counter-clockwise round, twice its area long.
core::Vector3 newell_normal(const std::vector<core::Point3>& points) noexcept {
    core::Vector3 normal{.x = 0.0, .y = 0.0, .z = 0.0};
    for (std::size_t index = 0; index < points.size(); ++index) {
        const core::Point3& a = points[index];
        const core::Point3& b = points[(index + 1) % points.size()];
        normal.x += (a.y - b.y) * (a.z + b.z);
        normal.y += (a.z - b.z) * (a.x + b.x);
        normal.z += (a.x - b.x) * (a.y + b.y);
    }
    return normal;
}

/// The mean of `points`, which are not none.
core::Point3 mean_of(const std::vector<core::Point3>& points) noexcept {
    core::Point3 sum{.x = 0.0, .y = 0.0, .z = 0.0};
    for (const core::Point3& point : points) {
        sum.x += point.x;
        sum.y += point.y;
        sum.z += point.z;
    }
    const auto count = static_cast<double>(points.size());
    return {.x = sum.x / count, .y = sum.y / count, .z = sum.z / count};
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
        if (closed) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message", "a closed curve needs at least %1 points, not %2"), least,
                points.size());
        }
        return detail::fail(
            GeometryErrorKind::InvalidArgument,
            core::marked("Message", "an open curve needs at least %1 points, not %2"), least,
            points.size());
    }
    for (std::size_t index = 0; index < points.size(); ++index) {
        if (auto checked = detail::check_point(
                core::Message{core::marked("Message", "point %1"), index + 1}, points[index]);
            !checked) {
            return checked;
        }
        if (index > 0) {
            if (auto apart = detail::check_apart(
                    core::Message{core::marked("Message", "points %1 and %2"), index, index + 1},
                    points[index - 1], points[index]);
                !apart) {
                return apart;
            }
        }
    }
    if (closed) {
        return detail::check_apart(core::phrase("Message", "the last point and the first"),
                                   points.back(), points.front());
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

/// The points of `shape`, a closed curve, as `outline_points` follows
/// them. The wire is held here, with one return, and only points leave:
/// an early return while the wire is alive sends the analyzer's count of
/// the kernel's reference-counted objects astray (a false
/// clang-analyzer-cplusplus.NewDelete report, as in surface.cpp).
std::expected<std::vector<core::Point3>, GeometryError> region_points(const TopoDS_Shape& shape) {
    std::expected<std::vector<core::Point3>, GeometryError> points = detail::fail(
        GeometryErrorKind::InvalidArgument, core::marked("Message", "the region must be a curve"));
    const std::optional<TopoDS_Wire> wire = as_wire(shape);
    if (wire && BRep_Tool::IsClosed(*wire)) {
        points = outline_points(*wire);
    } else if (wire) {
        points = detail::fail(GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "the region must be a closed curve"));
    }
    return points;
}

}  // namespace

std::expected<Shape, GeometryError> make_line(const core::Point3& from,
                                              const core::Point3& to) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure(
                {detail::check_point(core::phrase("Message", "the start"), from),
                 detail::check_point(core::phrase("Message", "the end"), to),
                 detail::check_apart(core::phrase("Message", "the ends"), from, to)});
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
        if (auto checked = detail::first_failure(
                {detail::check_point(core::phrase("Message", "the centre"), centre),
                 detail::check_length(core::phrase("Message", "the radius"), radius)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        return detail::to_direction(core::phrase("Message", "the normal"), normal)
            .transform([&](const gp_Dir& direction) {
                const gp_Circ circle{gp_Ax2{detail::to_gp(centre), direction}, radius.value()};
                return wire_of(BRepBuilderAPI_MakeEdge{circle}.Edge());
            });
    });
}

std::expected<Shape, GeometryError> make_arc(const core::Point3& start, const core::Point3& through,
                                             const core::Point3& end) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure(
                {detail::check_point(core::phrase("Message", "the start"), start),
                 detail::check_point(core::phrase("Message", "the middle"), through),
                 detail::check_point(core::phrase("Message", "the end"), end),
                 detail::check_apart(core::phrase("Message", "the start and the middle"), start,
                                     through),
                 detail::check_apart(core::phrase("Message", "the middle and the end"), through,
                                     end),
                 detail::check_apart(core::phrase("Message", "the start and the end"), start,
                                     end)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        if (distance_to_line(through, start, end) < kModelingTolerance.value()) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message",
                             "an arc's three points lie on one line: no circle passes "
                             "through them"));
        }
        // Three points all but on one line lie on a vast circle, which the
        // arc may go most of the way round: its radius is a size, held to
        // the extent like any other.
        if (const double radius = circumradius(start, through, end);
            radius > kModelingExtent.value()) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message",
                             "an arc's circle may have a radius of %1 mm at most, not %2"),
                kModelingExtent.value(), radius);
        }
        const GC_MakeArcOfCircle arc{detail::to_gp(start), detail::to_gp(through),
                                     detail::to_gp(end)};
        if (!arc.IsDone()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the arc could not be made"));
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
            return detail::fail(
                GeometryErrorKind::KernelFailure,
                core::marked("Message", "no curve could be fitted through the points"));
        }
        return wire_of(BRepBuilderAPI_MakeEdge{interpolate.Curve()}.Edge());
    });
}

std::expected<Shape, GeometryError> make_rectangle(const core::Point3& corner,
                                                   const core::Point3& opposite) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (auto checked = detail::first_failure(
                {detail::check_point(core::phrase("Message", "the corner"), corner),
                 detail::check_point(core::phrase("Message", "the opposite corner"), opposite),
                 detail::check_length(core::phrase("Message", "the width"),
                                      core::Millimetres{std::abs(opposite.x - corner.x)}),
                 detail::check_length(core::phrase("Message", "the height"),
                                      core::Millimetres{std::abs(opposite.y - corner.y)})});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        if (std::abs(opposite.z - corner.z) >= kModelingTolerance.value()) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message",
                                             "a rectangle's corners must be at one height, not z "
                                             "%1 and %2"),
                                corner.z, opposite.z);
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
        if (auto checked = detail::check_length(core::phrase("Message", "the step"), step);
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        const std::optional<TopoDS_Wire> wire = as_wire(detail::ShapeAccess::occt(curve));
        if (!wire) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "the shape must be a curve"));
        }
        const BRepAdaptor_CompCurve adaptor{*wire};
        const double length = GCPnts_AbscissaPoint::Length(adaptor);
        if (!std::isfinite(length) || length <= 0.0) {
            return detail::fail(
                GeometryErrorKind::KernelFailure,
                core::marked("Message", "the curve's length could not be measured"));
        }
        const double spans = std::ceil(length / step.value());
        if (!(spans < static_cast<double>(kSampleCap))) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message",
                             "a step of %1 mm along a curve %2 mm long needs more than %3 points"),
                step.value(), length, kSampleCap);
        }
        // Both ends: one point more than the spans between them.
        const auto count = static_cast<int>(spans) + 1;
        const GCPnts_UniformAbscissa uniform{adaptor, count};
        if (!uniform.IsDone() || uniform.NbPoints() != count) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the curve could not be divided evenly"));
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

std::expected<PlaneOutline, GeometryError> plane_outline(const Shape& curve) noexcept {
    return detail::guarded([&]() -> std::expected<PlaneOutline, GeometryError> {
        auto points = region_points(detail::ShapeAccess::occt(curve));
        if (!points) {
            return std::unexpected{std::move(points).error()};
        }
        const double tolerance = kModelingTolerance.value();
        // Closed, the last edge ends where the first began: that point once.
        if (points->size() > 1 && detail::distance(points->front(), points->back()) <= tolerance) {
            points->pop_back();
        }
        const core::Vector3 normal = newell_normal(*points);
        const double twice_area = std::hypot(normal.x, normal.y, normal.z);
        if (points->size() < kLeastOutline || !(twice_area > tolerance * tolerance)) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "the region encloses no area"));
        }
        const core::Vector3 unit{
            .x = normal.x / twice_area, .y = normal.y / twice_area, .z = normal.z / twice_area};
        const core::Point3 middle = mean_of(*points);
        const bool flat = std::ranges::all_of(*points, [&](const core::Point3& point) {
            const double off = ((point.x - middle.x) * unit.x) + ((point.y - middle.y) * unit.y) +
                               ((point.z - middle.z) * unit.z);
            return std::abs(off) <= tolerance;
        });
        if (!flat) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "the region must lie in a plane"));
        }
        constexpr core::Vector3 kAlongX{.x = 1.0, .y = 0.0, .z = 0.0};
        constexpr core::Vector3 kAlongY{.x = 0.0, .y = 1.0, .z = 0.0};
        const auto plane =
            core::Frame::make(middle, unit, std::abs(unit.x) > kNearlyAlongX ? kAlongY : kAlongX);
        if (!plane) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "the region's plane has no frame"));
        }
        PlaneOutline flat_outline{.plane = *plane, .outline = {}};
        flat_outline.outline.points.reserve(points->size());
        for (const core::Point3& point : *points) {
            const core::Vector3 offset{
                .x = point.x - middle.x, .y = point.y - middle.y, .z = point.z - middle.z};
            flat_outline.outline.points.push_back(
                {.x = (offset.x * plane->x().x) + (offset.y * plane->x().y) +
                      (offset.z * plane->x().z),
                 .y = (offset.x * plane->y().x) + (offset.y * plane->y().y) +
                      (offset.z * plane->y().z)});
        }
        return flat_outline;
    });
}

}  // namespace lilivy::geometry
