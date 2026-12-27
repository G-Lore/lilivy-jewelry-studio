// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/setting.hpp"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <NCollection_HArray1.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Wire.hxx>
#include <gp.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <expected>
#include <iterator>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "frame_placement.hpp"
#include "guarded.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "make_handle.hpp"
#include "valid.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

// The helpers below return plain shapes, not `expected`s, and pass each
// builder's output straight into the next, with no early return between
// them: the analyzer's NewDelete check misreads the kernel's reference
// count otherwise (as in cutter.cpp). A builder that could not build
// throws StdFail_NotDone from its `Shape()`, which `guarded` reports as a
// `KernelFailure`, and `detail::valid` refuses whatever else came out
// wrong.

/// How far, as a share of their mean, a round outline's points may be
/// from its centre: its rail is then a torus.
constexpr double kRoundSpread = 0.005;

/// The fewest points an outline has.
constexpr std::size_t kLeastPoints = 3;

/// The fewest points a rail's curve is fitted through, spaced evenly along
/// its outline: a curve through every point of a fine outline is a surface
/// of a hundred spans, which the kernel's booleans take seconds over.
constexpr std::size_t kRailPoints = 24;

/// How far, as a share of the rail's radius, an outline's point may be
/// from the polygon of the points its curve is fitted through: so near,
/// the rail's centre stays inside every prong it joins, even round a
/// narrow stone's tight corner.
constexpr double kRailHug = 0.5;

/// `count` points spaced evenly by length along the closed polygon
/// `points`, the first its first.
std::vector<core::Point2> resampled(const std::vector<core::Point2>& points, std::size_t count) {
    std::vector<double> starts{0.0};
    for (std::size_t index = 0; index < points.size(); ++index) {
        const core::Point2& from = points[index];
        const core::Point2& to = points[(index + 1) % points.size()];
        starts.push_back(starts.back() + std::hypot(to.x - from.x, to.y - from.y));
    }
    const double total = starts.back();
    std::vector<core::Point2> made;
    made.reserve(count);
    std::size_t side = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const double along = total * static_cast<double>(index) / static_cast<double>(count);
        while (side + 1 < points.size() && starts[side + 1] <= along) {
            ++side;
        }
        const core::Point2& from = points[side];
        const core::Point2& to = points[(side + 1) % points.size()];
        const double span = starts[side + 1] - starts[side];
        const double share = span > 0.0 ? (along - starts[side]) / span : 0.0;
        made.push_back(
            {.x = from.x + (share * (to.x - from.x)), .y = from.y + (share * (to.y - from.y))});
    }
    return made;
}

/// How far the furthest of `points` is from the closed polygon `polygon`.
double furthest_from(const std::vector<core::Point2>& points,
                     const std::vector<core::Point2>& polygon) {
    double furthest = 0.0;
    for (const core::Point2& point : points) {
        double nearest = std::numeric_limits<double>::infinity();
        for (std::size_t index = 0; index < polygon.size(); ++index) {
            const core::Point2& from = polygon[index];
            const core::Point2& to = polygon[(index + 1) % polygon.size()];
            const double dx = to.x - from.x;
            const double dy = to.y - from.y;
            const double square = (dx * dx) + (dy * dy);
            const double share =
                square > 0.0
                    ? std::clamp((((point.x - from.x) * dx) + ((point.y - from.y) * dy)) / square,
                                 0.0, 1.0)
                    : 0.0;
            nearest = std::min(nearest, std::hypot(point.x - (from.x + (share * dx)),
                                                   point.y - (from.y + (share * dy))));
        }
        furthest = std::max(furthest, nearest);
    }
    return furthest;
}

/// The points a rail's curve along `points` is fitted through: from
/// `kRailPoints` spaced evenly, twice as many each time until none of
/// `points` is further than `hug` from them, else `points` themselves.
std::vector<core::Point2> rail_points(const std::vector<core::Point2>& points, double hug) {
    for (std::size_t count = kRailPoints; count < points.size(); count *= 2) {
        std::vector<core::Point2> made = resampled(points, count);
        if (furthest_from(points, made) <= hug) {
            return made;
        }
    }
    return points;
}

/// A prong `length` long and `radius` thick, standing on the origin along
/// z: the half section in the plane y = 0 turned about z. A round tip ends
/// in a quarter circle about the point `radius` below the top.
TopoDS_Shape upright_prong(double length, double radius, core::ProngTip tip) {
    const bool round = tip == core::ProngTip::Round;
    const double shoulder = round ? length - radius : length;
    // The straight sides, from the top down the axis, out along the
    // bottom and up the side; a flat tip closes them across the top.
    BRepBuilderAPI_MakePolygon sides;
    sides.Add(gp_Pnt{0.0, 0.0, length});
    sides.Add(gp_Pnt{0.0, 0.0, 0.0});
    sides.Add(gp_Pnt{radius, 0.0, 0.0});
    sides.Add(gp_Pnt{radius, 0.0, shoulder});
    if (!round) {
        sides.Close();
    }
    BRepBuilderAPI_MakeWire section{sides.Wire()};
    if (round) {
        // A quarter circle from the side's top to the axis, through its
        // middle at 45°.
        constexpr double kCos45 = 0.70710678118654752;
        const GC_MakeArcOfCircle arc{gp_Pnt{radius, 0.0, shoulder},
                                     gp_Pnt{radius * kCos45, 0.0, shoulder + (radius * kCos45)},
                                     gp_Pnt{0.0, 0.0, length}};
        BRepBuilderAPI_MakeEdge cap{arc.Value()};
        section.Add(cap.Edge());
    }
    const BRepBuilderAPI_MakeFace face{section.Wire(), true};
    BRepPrimAPI_MakeRevol turned{face.Face(), gp::OZ()};
    return turned.Shape();
}

/// `shape`, standing on the origin along z, moved to stand on `foot`
/// along `axis`.
TopoDS_Shape stood_at(const TopoDS_Shape& shape, const gp_Pnt& foot, const gp_Dir& axis) {
    gp_Trsf placement;
    placement.SetDisplacement(gp_Ax3{}, gp_Ax3{foot, axis});
    BRepBuilderAPI_Transform placed{shape, placement, true};
    return placed.Shape();
}

/// A tube of `radius` about the smooth closed curve through `points`, in
/// the plane normal to `normal`: a circle carried round it, kept square to
/// it about `normal`, closed into a solid. Null if the curve could not be
/// fitted or the tube not closed.
TopoDS_Shape tube(const std::vector<gp_Pnt>& points, const gp_Dir& normal, double radius) {
    const int count = static_cast<int>(points.size());
    const auto array = detail::make_handle<NCollection_HArray1<gp_Pnt>>(1, count);
    for (int index = 1; index <= count; ++index) {
        array->SetValue(index, points[static_cast<std::size_t>(index - 1)]);
    }
    GeomAPI_Interpolate interpolate{array, true, kModelingTolerance.value()};
    interpolate.Perform();
    if (!interpolate.IsDone()) {
        return {};
    }
    const auto& curve = interpolate.Curve();
    gp_Pnt start;
    gp_Vec along;
    curve->D1(curve->FirstParameter(), start, along);
    BRepBuilderAPI_MakeWire spine{BRepBuilderAPI_MakeEdge{curve}.Edge()};
    BRepBuilderAPI_MakeWire circle{
        BRepBuilderAPI_MakeEdge{gp_Circ{gp_Ax2{start, gp_Dir{along}}, radius}}.Edge()};
    BRepOffsetAPI_MakePipeShell pipe{spine.Wire()};
    pipe.SetMode(normal);
    pipe.Add(circle.Wire());
    pipe.Build();
    if (!pipe.IsDone() || !pipe.MakeSolid()) {
        return {};
    }
    return pipe.Shape();
}

}  // namespace

std::expected<Shape, GeometryError> make_prong(const core::ProngPlacement& placement,
                                               core::Millimetres wire,
                                               core::ProngTip tip) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        const double radius = wire.value() / 2.0;
        const double length = detail::distance(placement.foot, placement.tip);
        if (auto checked = detail::first_failure(
                {detail::check_point(core::phrase("Message", "the prong's foot"), placement.foot),
                 detail::check_point(core::phrase("Message", "the prong's tip"), placement.tip),
                 detail::check_length(core::phrase("Message", "the wire's radius"),
                                      core::Millimetres{radius})});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        if (!(length >= radius + kModelingTolerance.value())) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message",
                                             "a prong's tip must be more than the wire's radius, "
                                             "%1 mm, above its foot, not %2 mm"),
                                radius, length);
        }
        return detail::to_direction(core::phrase("Message", "the prong's axis"), placement.axis)
            .and_then([&](const gp_Dir& axis) {
                return detail::valid(stood_at(upright_prong(length, radius, tip),
                                              detail::to_gp(placement.foot), axis),
                                     core::phrase("Message", "the prong"));
            });
    });
}

std::expected<Shape, GeometryError> make_bead(const core::Point3& point,
                                              const core::Vector3& normal,
                                              core::Millimetres diameter) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        const double radius = diameter.value() / 2.0;
        if (auto checked = detail::first_failure(
                {detail::check_point(core::phrase("Message", "the bead's centre"), point),
                 detail::check_length(core::phrase("Message", "the bead's radius"),
                                      core::Millimetres{radius})});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        return detail::to_direction(core::phrase("Message", "the bead's normal"), normal)
            .and_then([&](const gp_Dir& up) {
                // The ball's poles 45° off the normal: on it, the curve the
                // ball meets the surface on runs along its own equator, and
                // square to it, past its poles a hair's breadth off a curved
                // surface; the kernel's intersection loses either, and a union
                // of such beads comes out invalid or in pieces.
                const gp_Ax2 square{detail::to_gp(point), up};
                const gp_Dir tilted{gp_Vec{up} + gp_Vec{square.XDirection()}};
                return detail::valid(
                    BRepPrimAPI_MakeSphere{gp_Ax2{detail::to_gp(point), tilted}, radius}.Solid(),
                    core::phrase("Message", "the bead"));
            });
    });
}

std::expected<Shape, GeometryError> make_rail(const core::Outline& outline,
                                              const core::Frame& frame,
                                              core::Millimetres wire) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        const double radius = wire.value() / 2.0;
        if (auto checked = detail::check_length(core::phrase("Message", "the wire's radius"),
                                                core::Millimetres{radius});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        const std::vector<core::Point2>& points = outline.points;
        if (points.size() < kLeastPoints) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message", "a rail needs an outline of %1 points or more, not %2"),
                kLeastPoints, points.size());
        }
        core::Point2 centre{.x = 0.0, .y = 0.0};
        for (const core::Point2& point : points) {
            centre.x += point.x;
            centre.y += point.y;
        }
        centre.x /= static_cast<double>(points.size());
        centre.y /= static_cast<double>(points.size());
        std::vector<double> reaches;
        reaches.reserve(points.size());
        std::ranges::transform(points, std::back_inserter(reaches),
                               [&centre](const core::Point2& point) {
                                   return std::hypot(point.x - centre.x, point.y - centre.y);
                               });
        const auto [nearest, furthest] = std::ranges::minmax(reaches);
        const double mean = std::accumulate(reaches.begin(), reaches.end(), 0.0) /
                            static_cast<double>(reaches.size());
        if (furthest - nearest <= kRoundSpread * mean) {
            return make_torus(frame.place({.x = centre.x, .y = centre.y, .z = 0.0}), frame.z(),
                              core::Millimetres{mean}, core::Millimetres{radius});
        }
        std::vector<gp_Pnt> placed;
        const std::vector<core::Point2> fitted = rail_points(points, kRailHug * radius);
        placed.reserve(fitted.size());
        for (const core::Point2& point : fitted) {
            const core::Point3 at = frame.place({.x = point.x, .y = point.y, .z = 0.0});
            if (auto checked = detail::check_point(core::phrase("Message", "a rail's point"), at);
                !checked) {
                return std::unexpected{std::move(checked).error()};
            }
            placed.push_back(detail::to_gp(at));
        }
        const TopoDS_Shape made =
            tube(placed, gp_Dir{frame.z().x, frame.z().y, frame.z().z}, radius);
        if (made.IsNull()) {
            return detail::fail(
                GeometryErrorKind::KernelFailure,
                core::marked("Message", "the rail could not be made round its outline"));
        }
        return detail::valid(made, core::phrase("Message", "the rail"));
    });
}

}  // namespace lilivy::geometry
