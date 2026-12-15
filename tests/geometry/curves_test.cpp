// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/curves.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/display.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;
using core::Vector3;

constexpr Millimetres kDeflection{0.01};
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr double kExact = 1e-9;
constexpr Point3 kOrigin{0.0, 0.0, 0.0};
constexpr Vector3 kUp{0.0, 0.0, 1.0};
// Just closer than the modeling tolerance: the same point, to the project.
const double kTooClose = std::nextafter(kModelingTolerance.value(), 0.0);

void expect_rejected(const std::expected<Shape, GeometryError>& result) {
    ASSERT_FALSE(result.has_value()) << "a curve was made";
    EXPECT_EQ(result.error().kind, GeometryErrorKind::InvalidArgument) << result.error().message;
}

/// `curve` as displayed: no triangles, and its edges' polylines.
core::Wireframe drawn(const std::expected<Shape, GeometryError>& curve) {
    EXPECT_TRUE(curve.has_value()) << curve.error().message;
    if (!curve.has_value()) {
        return {};
    }
    auto shown = display(*curve, kDeflection);
    EXPECT_TRUE(shown.has_value()) << shown.error().message;
    if (!shown.has_value()) {
        return {};
    }
    EXPECT_TRUE(shown->mesh.triangles.empty()) << "a curve has no faces";
    return std::move(shown->edges);
}

bool near(const Point3& a, const Point3& b) {
    return std::abs(a.x - b.x) < kExact && std::abs(a.y - b.y) < kExact &&
           std::abs(a.z - b.z) < kExact;
}

/// Whether some polyline of `wire` starts or ends at `point`.
bool has_end(const core::Wireframe& wire, const Point3& point) {
    return std::ranges::any_of(wire.edges, [&point](const core::Polyline& line) {
        return !line.points.empty() &&
               (near(line.points.front(), point) || near(line.points.back(), point));
    });
}

/// How far `point` is from the nearest segment of `line`.
double distance_to(const std::vector<Point3>& line, const Point3& point) {
    double nearest = kInfinity;
    for (std::size_t index = 1; index < line.size(); ++index) {
        const Point3& a = line.at(index - 1);
        const Point3& b = line.at(index);
        const double ab_x = b.x - a.x;
        const double ab_y = b.y - a.y;
        const double ab_z = b.z - a.z;
        const double length_squared = (ab_x * ab_x) + (ab_y * ab_y) + (ab_z * ab_z);
        const double along =
            ((point.x - a.x) * ab_x) + ((point.y - a.y) * ab_y) + ((point.z - a.z) * ab_z);
        const double t = length_squared > 0.0 ? std::clamp(along / length_squared, 0.0, 1.0) : 0.0;
        nearest =
            std::min(nearest, std::hypot(a.x + (t * ab_x) - point.x, a.y + (t * ab_y) - point.y,
                                         a.z + (t * ab_z) - point.z));
    }
    return nearest;
}

TEST(MakeLine, IsOneEdgeBetweenItsEnds) {
    const core::Wireframe wire = drawn(make_line(Point3{1.0, 2.0, 3.0}, Point3{4.0, 6.0, 3.0}));
    ASSERT_EQ(wire.edges.size(), 1U);
    EXPECT_TRUE(has_end(wire, Point3{1.0, 2.0, 3.0}));
    EXPECT_TRUE(has_end(wire, Point3{4.0, 6.0, 3.0}));
}

TEST(MakeLine, RejectsCoincidentOrNonFiniteEnds) {
    expect_rejected(make_line(kOrigin, kOrigin));
    expect_rejected(make_line(kOrigin, Point3{kTooClose, 0.0, 0.0}));
    expect_rejected(make_line(kOrigin, Point3{kNaN, 1.0, 0.0}));
    expect_rejected(make_line(Point3{kInfinity, 0.0, 0.0}, kOrigin));
    EXPECT_TRUE(make_line(kOrigin, Point3{kModelingTolerance.value(), 0.0, 0.0}).has_value());
}

TEST(MakePolyline, HasOneEdgePerSegment) {
    const std::array<Point3, 3> points{{{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 3.0, 0.0}}};
    EXPECT_EQ(drawn(make_polyline(points, false)).edges.size(), 2U);
    const core::Wireframe closed = drawn(make_polyline(points, true));
    ASSERT_EQ(closed.edges.size(), 3U);
    for (const Point3& point : points) {
        EXPECT_TRUE(has_end(closed, point));
    }
}

TEST(MakePolyline, RejectsTooFewOrRepeatedPoints) {
    const std::array<Point3, 1> one{{{0.0, 0.0, 0.0}}};
    const std::array<Point3, 2> two{{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}}};
    const std::array<Point3, 3> repeated{{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 0.0, 0.0}}};
    const std::array<Point3, 3> back_to_start{{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, 0.0}}};
    const std::array<Point3, 2> not_finite{{{0.0, 0.0, 0.0}, {1.0, kNaN, 0.0}}};
    expect_rejected(make_polyline({}, false));
    expect_rejected(make_polyline(one, false));
    expect_rejected(make_polyline(two, true));
    expect_rejected(make_polyline(repeated, false));
    expect_rejected(make_polyline(back_to_start, true));
    expect_rejected(make_polyline(not_finite, false));
    EXPECT_TRUE(make_polyline(two, false).has_value());
    // Open, a return to the start is just another corner.
    EXPECT_TRUE(make_polyline(back_to_start, false).has_value());
}

// One closed polyline, every point on the circle, in the plane normal to
// the normal.
TEST(MakeCircle, IsOneClosedEdgeAtTheRadius) {
    constexpr Point3 kCentre{1.0, 2.0, 3.0};
    constexpr double kRadius = 5.0;
    const core::Wireframe wire =
        drawn(make_circle(kCentre, Vector3{0.0, 0.0, 2.0}, Millimetres{kRadius}));
    ASSERT_EQ(wire.edges.size(), 1U);
    const core::Polyline& line = wire.edges.front();
    ASSERT_GT(line.points.size(), 8U);
    EXPECT_TRUE(near(line.points.front(), line.points.back()));
    for (const Point3& point : line.points) {
        EXPECT_NEAR(std::hypot(point.x - kCentre.x, point.y - kCentre.y), kRadius,
                    kDeflection.value());
        EXPECT_NEAR(point.z, kCentre.z, kExact);
    }
}

TEST(MakeCircle, RejectsABadCentreNormalOrRadius) {
    expect_rejected(make_circle(kOrigin, kUp, Millimetres{0.0}));
    expect_rejected(make_circle(kOrigin, kUp, Millimetres{kTooClose}));
    expect_rejected(make_circle(kOrigin, kUp, Millimetres{-1.0}));
    expect_rejected(make_circle(kOrigin, kUp, Millimetres{kInfinity}));
    expect_rejected(make_circle(kOrigin, Vector3{0.0, 0.0, 0.0}, Millimetres{1.0}));
    expect_rejected(make_circle(kOrigin, Vector3{0.0, kNaN, 1.0}, Millimetres{1.0}));
    expect_rejected(make_circle(Point3{kNaN, 0.0, 0.0}, kUp, Millimetres{1.0}));
}

// From the start, through the middle, to the end: a half circle of radius
// 2 about the origin.
TEST(MakeArc, RunsFromItsStartThroughItsMiddleToItsEnd) {
    const core::Wireframe wire =
        drawn(make_arc(Point3{2.0, 0.0, 0.0}, Point3{0.0, 2.0, 0.0}, Point3{-2.0, 0.0, 0.0}));
    ASSERT_EQ(wire.edges.size(), 1U);
    const core::Polyline& line = wire.edges.front();
    EXPECT_TRUE(has_end(wire, Point3{2.0, 0.0, 0.0}));
    EXPECT_TRUE(has_end(wire, Point3{-2.0, 0.0, 0.0}));
    for (const Point3& point : line.points) {
        EXPECT_NEAR(std::hypot(point.x, point.y), 2.0, kExact);
        EXPECT_GE(point.y, -kExact) << "the arc went the other way round";
    }
}

TEST(MakeArc, RejectsCollinearOrCoincidentPoints) {
    expect_rejected(make_arc(kOrigin, Point3{1.0, 0.0, 0.0}, Point3{2.0, 0.0, 0.0}));
    expect_rejected(make_arc(kOrigin, Point3{1.0, kTooClose, 0.0}, Point3{2.0, 0.0, 0.0}));
    // Beyond the end is on the line too.
    expect_rejected(make_arc(kOrigin, Point3{3.0, 0.0, 0.0}, Point3{2.0, 0.0, 0.0}));
    expect_rejected(make_arc(kOrigin, kOrigin, Point3{2.0, 1.0, 0.0}));
    expect_rejected(make_arc(kOrigin, Point3{1.0, 1.0, 0.0}, Point3{1.0, 1.0, 0.0}));
    expect_rejected(make_arc(kOrigin, Point3{1.0, 1.0, 0.0}, kOrigin));
    expect_rejected(make_arc(kOrigin, Point3{1.0, 1.0, kNaN}, Point3{2.0, 0.0, 0.0}));
    // All but on one line: a circle hundreds of kilometres across, which the
    // arc would go most of the way round.
    expect_rejected(
        make_arc(Point3{-1000.0, 0.0, 0.0}, Point3{1000.0, 0.01, 0.0}, Point3{-990.0, 0.0, 0.0}));
    expect_rejected(make_arc(Point3{-1000.0, 0.0, 0.0}, Point3{1000.0, 0.001, 0.0},
                             Point3{-999.998, 0.0, 0.0}));
    EXPECT_TRUE(make_arc(Point3{999.0, 0.0, 0.0}, Point3{0.0, 999.0, 0.0}, Point3{-999.0, 0.0, 0.0})
                    .has_value());
}

// The curve passes through every point it was given: the ends are its
// ends, and a point inside lies on its polyline to within the deflection.
TEST(MakeInterpolatedCurve, PassesThroughItsPoints) {
    const std::array<Point3, 4> points{
        {{0.0, 0.0, 0.0}, {1.0, 2.0, 0.0}, {3.0, 1.0, 1.0}, {4.0, 3.0, 0.0}}};
    const core::Wireframe open = drawn(make_interpolated_curve(points, false));
    ASSERT_EQ(open.edges.size(), 1U);
    EXPECT_TRUE(has_end(open, points.front()));
    EXPECT_TRUE(has_end(open, points.back()));
    const std::vector<Point3>& line = open.edges.front().points;
    for (const Point3& point : std::span(points).subspan(1, 2)) {
        EXPECT_LE(distance_to(line, point), kDeflection.value()) << point.x;
    }
    const core::Wireframe closed = drawn(make_interpolated_curve(points, true));
    ASSERT_EQ(closed.edges.size(), 1U);
    EXPECT_TRUE(near(closed.edges.front().points.front(), closed.edges.front().points.back()));
}

TEST(MakeInterpolatedCurve, RejectsTooFewOrRepeatedPoints) {
    const std::array<Point3, 1> one{{{0.0, 0.0, 0.0}}};
    const std::array<Point3, 2> two{{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}}};
    const std::array<Point3, 3> repeated{{{0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, {1.0, 1.0, 0.0}}};
    const std::array<Point3, 3> back_to_start{
        {{0.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 0.0, kTooClose}}};
    const std::array<Point3, 2> not_finite{{{0.0, 0.0, 0.0}, {kInfinity, 1.0, 0.0}}};
    expect_rejected(make_interpolated_curve({}, false));
    expect_rejected(make_interpolated_curve(one, false));
    expect_rejected(make_interpolated_curve(two, true));
    expect_rejected(make_interpolated_curve(repeated, false));
    expect_rejected(make_interpolated_curve(back_to_start, true));
    expect_rejected(make_interpolated_curve(not_finite, false));
    EXPECT_TRUE(make_interpolated_curve(two, false).has_value());
}

TEST(MakeRectangle, IsFourEdgesAtItsCornersHeight) {
    const core::Wireframe wire =
        drawn(make_rectangle(Point3{3.0, 4.0, 2.0}, Point3{1.0, 1.0, 2.0}));
    ASSERT_EQ(wire.edges.size(), 4U);
    for (const Point3& corner : {Point3{3.0, 4.0, 2.0}, Point3{1.0, 4.0, 2.0},
                                 Point3{1.0, 1.0, 2.0}, Point3{3.0, 1.0, 2.0}}) {
        EXPECT_TRUE(has_end(wire, corner));
    }
    const auto box = core::bounds(wire);
    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(box->min.x, 1.0, kExact);
    EXPECT_NEAR(box->max.y, 4.0, kExact);
}

TEST(MakeRectangle, RejectsAFlatSideOrCornersAtTwoHeights) {
    expect_rejected(make_rectangle(kOrigin, Point3{0.0, 2.0, 0.0}));
    expect_rejected(make_rectangle(kOrigin, Point3{2.0, kTooClose, 0.0}));
    expect_rejected(make_rectangle(kOrigin, Point3{2.0, 2.0, 1.0}));
    expect_rejected(make_rectangle(kOrigin, Point3{2.0, kNaN, 0.0}));
    EXPECT_TRUE(make_rectangle(kOrigin, Point3{2.0, 2.0, kTooClose}).has_value());
}

double distance(const Point3& from, const Point3& to) {
    return std::hypot(to.x - from.x, to.y - from.y, to.z - from.z);
}

// A circle sampled every 0.1 mm or less: 315 points evenly round it (2π ·
// 5 / 0.1 is 314.2 spans), each on it, the first not repeated, closed.
TEST(SampleCurve, PutsPointsEvenlyRoundACircle) {
    constexpr Point3 kCentre{1.0, 2.0, 3.0};
    constexpr double kRadius = 5.0;
    const auto circle = make_circle(kCentre, kUp, Millimetres{kRadius});
    ASSERT_TRUE(circle.has_value());
    ASSERT_TRUE(is_curve(*circle));
    const auto sampled = sample_curve(*circle, Millimetres{0.1});
    ASSERT_TRUE(sampled.has_value()) << sampled.error().message;
    EXPECT_TRUE(sampled->closed);
    const std::vector<Point3>& points = sampled->points;
    ASSERT_EQ(points.size(), 315U);
    const double chord = distance(points[0], points[1]);
    EXPECT_LE(chord, 0.1);
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Point3& point = points[index];
        EXPECT_NEAR(std::hypot(point.x - kCentre.x, point.y - kCentre.y), kRadius, 1e-7);
        EXPECT_NEAR(point.z, kCentre.z, 1e-7);
        // The last back to the first too: evenly round the whole circle.
        EXPECT_NEAR(distance(point, points[(index + 1) % points.size()]), chord, 1e-6) << index;
    }
}

// An open curve keeps both its ends: 10 mm at most 3 mm apart is four
// spans of 2.5 mm.
TEST(SampleCurve, KeepsBothEndsOfAnOpenCurve) {
    const auto line = make_line(kOrigin, Point3{10.0, 0.0, 0.0});
    ASSERT_TRUE(line.has_value());
    const auto sampled = sample_curve(*line, Millimetres{3.0});
    ASSERT_TRUE(sampled.has_value()) << sampled.error().message;
    EXPECT_FALSE(sampled->closed);
    ASSERT_EQ(sampled->points.size(), 5U);
    for (std::size_t index = 0; index < sampled->points.size(); ++index) {
        EXPECT_NEAR(sampled->points[index].x, 2.5 * static_cast<double>(index), 1e-7);
    }
}

// Only a curve is sampled, at a step the project can measure, into no
// more than the cap's points.
TEST(SampleCurve, RefusesWhatIsNotACurveOrAStep) {
    const auto box = make_box(Millimetres{2.0}, Millimetres{2.0}, Millimetres{2.0});
    ASSERT_TRUE(box.has_value());
    EXPECT_FALSE(is_curve(*box));
    const auto solid = sample_curve(*box, Millimetres{0.1});
    ASSERT_FALSE(solid.has_value());
    EXPECT_EQ(solid.error().kind, GeometryErrorKind::InvalidArgument);

    const auto line = make_line(Point3{-500.0, 0.0, 0.0}, Point3{500.0, 0.0, 0.0});
    ASSERT_TRUE(line.has_value());
    for (const double step : {0.0, kTooClose, kNaN, kInfinity, 1001.0, 0.001}) {
        const auto refused = sample_curve(*line, Millimetres{step});
        ASSERT_FALSE(refused.has_value()) << step;
        EXPECT_EQ(refused.error().kind, GeometryErrorKind::InvalidArgument) << step;
    }
}

}  // namespace
}  // namespace lilivy::geometry
