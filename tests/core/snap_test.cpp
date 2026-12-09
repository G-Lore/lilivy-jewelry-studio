// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/snap.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/core/wireframe.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-6;

double dot(const Vector3& lhs, const Vector3& rhs) {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

// Each view's plane faces the eye: a ray from the view's centre meets it
// head on, at the origin the view looks at.
TEST(PlaneFor, EachViewLooksStraightAtItsPlane) {
    struct Expected {
        StandardView view;
        Vector3 normal;
        Vector3 x_axis;
    };
    const std::array cases{
        Expected{StandardView::Top, {0, 0, 1}, {1, 0, 0}},
        Expected{StandardView::Front, {0, -1, 0}, {1, 0, 0}},
        Expected{StandardView::Right, {1, 0, 0}, {0, 1, 0}},
        Expected{StandardView::Perspective, {0, 0, 1}, {1, 0, 0}},
    };
    for (const Expected& expected : cases) {
        const ConstructionPlane plane = plane_for(expected.view);
        EXPECT_NEAR(dot(plane.normal, expected.normal), 1.0, kTolerance);
        EXPECT_NEAR(dot(plane.x_axis, expected.x_axis), 1.0, kTolerance);
        EXPECT_NEAR(dot(plane.normal, plane.x_axis), 0.0, kTolerance);
        const Ray centre = Camera::standard(expected.view).ray_at(0.0F, 0.0F, 1.0F);
        const auto hit = intersect(centre, plane);
        ASSERT_TRUE(hit.has_value());
        EXPECT_NEAR(hit->x, 0.0, 1e-4);
        EXPECT_NEAR(hit->y, 0.0, 1e-4);
        EXPECT_NEAR(hit->z, 0.0, 1e-4);
    }
}

TEST(Intersect, RayMeetsThePlaneAhead) {
    const Ray down{.origin = {.x = 2.0F, .y = 3.0F, .z = 10.0F},
                   .direction = {.x = 0.0F, .y = 0.6F, .z = -0.8F}};
    const auto hit = intersect(down, plane_for(StandardView::Top));
    ASSERT_TRUE(hit.has_value());
    EXPECT_NEAR(hit->x, 2.0, kTolerance);
    EXPECT_NEAR(hit->y, 10.5, 1e-5);
    EXPECT_NEAR(hit->z, 0.0, 1e-5);
}

TEST(Intersect, RayAlongThePlaneMeetsNothing) {
    const Ray along{.origin = {.x = 0.0F, .y = 0.0F, .z = 1.0F},
                    .direction = {.x = 1.0F, .y = 0.0F, .z = 0.0F}};
    EXPECT_FALSE(intersect(along, plane_for(StandardView::Top)).has_value());
}

TEST(Intersect, PlaneBehindTheRayIsNotMet) {
    const Ray up{.origin = {.x = 0.0F, .y = 0.0F, .z = 1.0F},
                 .direction = {.x = 0.0F, .y = 0.0F, .z = 1.0F}};
    EXPECT_FALSE(intersect(up, plane_for(StandardView::Top)).has_value());
}

// Through the identity matrix, x and y in [−1, 1] fill a 200 × 200 view:
// model point (x, y) is pixel (100 + 100x, 100 − 100y).
SnapQuery query_at(float x, float y, SnapKindSet enabled = SnapKindSet::all()) {
    return {.view_projection = Mat4::identity(),
            .width = 200.0F,
            .height = 200.0F,
            .x = x,
            .y = y,
            .radius = 10.0F,
            .enabled = enabled};
}

SnapCandidate candidate(double x, double y, SnapKind kind) {
    return {.point = {.x = x, .y = y, .z = 0.0}, .kind = kind};
}

TEST(FindSnap, NearestCandidateWins) {
    const std::vector candidates{candidate(0.0, 0.0, SnapKind::Mid),
                                 candidate(0.05, 0.0, SnapKind::End)};
    const std::array sources{SnapSource{.candidates = candidates, .lines = {}}};
    // Pixel (104, 100): 4 px from the Mid at (100, 100), 1 px from the End.
    const auto snap = find_snap(sources, query_at(104.0F, 100.0F));
    ASSERT_TRUE(snap.has_value());
    EXPECT_EQ(snap->kind, SnapKind::End);
    EXPECT_NEAR(snap->point.x, 0.05, kTolerance);
}

TEST(FindSnap, DisabledKindIsPassedOver) {
    const std::vector candidates{candidate(0.0, 0.0, SnapKind::Mid),
                                 candidate(0.05, 0.0, SnapKind::End)};
    const std::array sources{SnapSource{.candidates = candidates, .lines = {}}};
    SnapKindSet enabled = SnapKindSet::all();
    enabled.set(SnapKind::End, false);
    const auto snap = find_snap(sources, query_at(104.0F, 100.0F, enabled));
    ASSERT_TRUE(snap.has_value());
    EXPECT_EQ(snap->kind, SnapKind::Mid);
    EXPECT_FALSE(find_snap(sources, query_at(104.0F, 100.0F, SnapKindSet::none())).has_value());
}

// Within a pixel of each other, the kind ranked first wins over the nearer
// one: End, Point, Centre, Quad, Mid, Near.
TEST(FindSnap, TieGoesToTheKindRankedFirst) {
    const std::array ranked{SnapKind::End,  SnapKind::Point, SnapKind::Centre,
                            SnapKind::Quad, SnapKind::Mid,   SnapKind::Near};
    for (std::size_t first = 0; first + 1 < ranked.size(); ++first) {
        // The lower-ranked kind 0.3 px nearer the cursor than the other.
        const std::vector candidates{candidate(0.0, 0.0, ranked.at(first + 1)),
                                     candidate(0.003, 0.0, ranked.at(first))};
        const std::array sources{SnapSource{.candidates = candidates, .lines = {}}};
        const auto snap = find_snap(sources, query_at(99.0F, 100.0F));
        ASSERT_TRUE(snap.has_value());
        EXPECT_EQ(snap->kind, ranked.at(first)) << "at rank " << first;
    }
}

// A tie is within a pixel of the nearest: further than that, the nearer
// kind wins, whatever its rank.
TEST(FindSnap, NearerByMoreThanAPixelBeatsRank) {
    const std::vector candidates{candidate(0.0, 0.0, SnapKind::Mid),
                                 candidate(0.03, 0.0, SnapKind::End)};
    const std::array sources{SnapSource{.candidates = candidates, .lines = {}}};
    // 0.5 px from the Mid, 2.5 px from the End.
    const auto snap = find_snap(sources, query_at(100.5F, 100.0F));
    ASSERT_TRUE(snap.has_value());
    EXPECT_EQ(snap->kind, SnapKind::Mid);
}

TEST(FindSnap, RadiusIsInclusive) {
    const std::vector candidates{candidate(0.0, 0.0, SnapKind::End)};
    const std::array sources{SnapSource{.candidates = candidates, .lines = {}}};
    EXPECT_TRUE(find_snap(sources, query_at(110.0F, 100.0F)).has_value());
    EXPECT_FALSE(find_snap(sources, query_at(110.5F, 100.0F)).has_value());
}

// Near is the point of an edge under the cursor, and loses a tie to the
// edge's end.
TEST(FindSnap, NearFollowsTheEdge) {
    const std::vector lines{Polyline{.points = {{-0.5, 0, 0}, {0.5, 0, 0}}}};
    const std::vector ends{candidate(-0.5, 0.0, SnapKind::End), candidate(0.5, 0.0, SnapKind::End)};
    const std::array sources{SnapSource{.candidates = ends, .lines = lines}};
    const auto near = find_snap(sources, query_at(120.0F, 104.0F));
    ASSERT_TRUE(near.has_value());
    EXPECT_EQ(near->kind, SnapKind::Near);
    EXPECT_NEAR(near->point.x, 0.2, 1e-5);
    EXPECT_NEAR(near->point.y, 0.0, kTolerance);
    const auto end = find_snap(sources, query_at(150.0F, 103.0F));
    ASSERT_TRUE(end.has_value());
    EXPECT_EQ(end->kind, SnapKind::End);
}

// Under perspective, the Near point is where the cursor is on the screen,
// not the same fraction of the way along the edge in depth.
TEST(FindSnap, NearIsPerspectiveCorrect) {
    const Mat4 projection = perspective(1.0F, 1.0F, 0.1F, 100.0F);
    const std::vector lines{Polyline{.points = {{1, 0, -2}, {1, 0, -20}}}};
    const std::array sources{SnapSource{.candidates = {}, .lines = lines}};
    const Vec3 at = transform_point(projection, {.x = 1.0F, .y = 0.0F, .z = -5.0F});
    SnapQuery query = query_at((at.x + 1.0F) * 100.0F, 100.0F);
    query.view_projection = projection;
    const auto snap = find_snap(sources, query);
    ASSERT_TRUE(snap.has_value());
    EXPECT_NEAR(snap->point.z, -5.0, 1e-3);
}

TEST(FindSnap, CandidateNearerThanTheNearPlaneIsLeftOut) {
    const Mat4 projection = perspective(1.0F, 1.0F, 0.1F, 100.0F);
    const std::vector candidates{SnapCandidate{.point = {0, 0, -0.05}, .kind = SnapKind::End}};
    const std::array sources{SnapSource{.candidates = candidates, .lines = {}}};
    SnapQuery query = query_at(100.0F, 100.0F);
    query.view_projection = projection;
    EXPECT_FALSE(find_snap(sources, query).has_value());
}

// Only what the view shows snaps: an End 3 px past its right edge, and an
// edge there wholly outside it, are not snapped to from 2 px inside it,
// 5 px away, well within the radius.
TEST(FindSnap, WhatIsOutsideTheViewIsLeftOut) {
    const std::vector candidates{candidate(1.03, 0.0, SnapKind::End)};
    const std::vector lines{Polyline{.points = {{1.03, -0.5, 0}, {1.03, 0.5, 0}}}};
    const std::array sources{SnapSource{.candidates = candidates, .lines = lines}};
    EXPECT_FALSE(find_snap(sources, query_at(198.0F, 100.0F)).has_value());
    // The same End and edge 3 px inside the view do snap.
    const std::vector inside{candidate(0.97, 0.0, SnapKind::End)};
    const std::vector inside_lines{Polyline{.points = {{0.97, -0.5, 0}, {0.97, 0.5, 0}}}};
    const std::array shown{SnapSource{.candidates = inside, .lines = inside_lines}};
    const auto snap = find_snap(shown, query_at(198.0F, 100.0F));
    ASSERT_TRUE(snap.has_value());
    EXPECT_EQ(snap->kind, SnapKind::End);
}

void expect_point(const Point3& actual, const Point3& expected) {
    EXPECT_NEAR(actual.x, expected.x, kTolerance);
    EXPECT_NEAR(actual.y, expected.y, kTolerance);
    EXPECT_NEAR(actual.z, expected.z, kTolerance);
}

TEST(GridStep, LengthsAreTheFourSteps) {
    EXPECT_DOUBLE_EQ(grid_step_length(GridStep::Tenth), 0.1);
    EXPECT_DOUBLE_EQ(grid_step_length(GridStep::Quarter), 0.25);
    EXPECT_DOUBLE_EQ(grid_step_length(GridStep::Half), 0.5);
    EXPECT_DOUBLE_EQ(grid_step_length(GridStep::One), 1.0);
}

// The same point in plane coordinates, (3.2, 1.7), rounds to (3.0, 1.5) in
// every view: along the plane's x axis and the axis square to it.
TEST(SnapToGrid, RoundsInEachViewsPlane) {
    struct Case {
        StandardView view;
        Point3 given;
        Point3 expected;
    };
    const std::array cases{
        Case{StandardView::Top, {3.2, 1.7, 0.0}, {3.0, 1.5, 0.0}},
        Case{StandardView::Perspective, {3.2, 1.7, 0.0}, {3.0, 1.5, 0.0}},
        Case{StandardView::Front, {3.2, 0.0, 1.7}, {3.0, 0.0, 1.5}},
        Case{StandardView::Right, {0.0, 3.2, 1.7}, {0.0, 3.0, 1.5}},
    };
    for (const Case& test : cases) {
        expect_point(snap_to_grid(test.given, plane_for(test.view), GridStep::Half), test.expected);
    }
}

TEST(SnapToGrid, EachStepRoundsToItsOwnMultiple) {
    const ConstructionPlane top = plane_for(StandardView::Top);
    const Point3 given{.x = 0.37, .y = 0.0, .z = 0.0};
    EXPECT_NEAR(snap_to_grid(given, top, GridStep::Tenth).x, 0.4, kTolerance);
    EXPECT_NEAR(snap_to_grid(given, top, GridStep::Quarter).x, 0.25, kTolerance);
    EXPECT_NEAR(snap_to_grid(given, top, GridStep::Half).x, 0.5, kTolerance);
    EXPECT_NEAR(snap_to_grid(given, top, GridStep::One).x, 0.0, kTolerance);
}

TEST(SnapToGrid, NegativeCoordinatesRoundToTheNearest) {
    expect_point(snap_to_grid({-3.2, -1.7, 0.0}, plane_for(StandardView::Top), GridStep::Half),
                 {-3.0, -1.5, 0.0});
}

// Halfway between two lines goes away from the origin, either side; a
// point on a line stays.
TEST(SnapToGrid, HalfwayGoesAwayFromTheOrigin) {
    const ConstructionPlane top = plane_for(StandardView::Top);
    expect_point(snap_to_grid({0.25, -0.25, 0.0}, top, GridStep::Half), {0.5, -0.5, 0.0});
    expect_point(snap_to_grid({0.75, -0.75, 0.0}, top, GridStep::Half), {1.0, -1.0, 0.0});
    expect_point(snap_to_grid({1.5, -2.0, 0.0}, top, GridStep::Half), {1.5, -2.0, 0.0});
}

// A decimal halfway that binary cannot hold (0.15 / 0.1 is
// 1.4999999999999998) is still halfway.
TEST(SnapToGrid, DecimalHalfwayGoesAwayFromTheOrigin) {
    const ConstructionPlane top = plane_for(StandardView::Top);
    expect_point(snap_to_grid({0.15, -0.15, 0.0}, top, GridStep::Tenth), {0.2, -0.2, 0.0});
    expect_point(snap_to_grid({0.35, -0.35, 0.0}, top, GridStep::Tenth), {0.4, -0.4, 0.0});
}

TEST(SnapToGrid, KeepsTheDistanceOffThePlane) {
    expect_point(snap_to_grid({3.2, 1.7, 2.3}, plane_for(StandardView::Top), GridStep::Half),
                 {3.0, 1.5, 2.3});
}

// The axes need not be of unit length, and the plane need not pass
// through the world origin: the grid starts at the plane's own.
TEST(SnapToGrid, CountsFromThePlanesOriginAlongItsAxes) {
    const ConstructionPlane plane{.origin = {.x = 0.1, .y = 0.2, .z = 0.0},
                                  .normal = {.x = 0.0, .y = 0.0, .z = 2.0},
                                  .x_axis = {.x = 3.0, .y = 0.0, .z = 0.0}};
    expect_point(snap_to_grid({1.3, 0.9, 0.0}, plane, GridStep::One), {1.1, 1.2, 0.0});
}

TEST(Ortho, KeepsTheMoveAlongTheNearerAxis) {
    const ConstructionPlane top = plane_for(StandardView::Top);
    const Point3 from{.x = 1.0, .y = 1.0, .z = 0.0};
    expect_point(ortho(from, {4.0, 2.0, 0.0}, top), {4.0, 1.0, 0.0});
    expect_point(ortho(from, {2.0, 5.0, 0.0}, top), {1.0, 5.0, 0.0});
    expect_point(ortho(from, {-3.0, 0.0, 0.0}, top), {-3.0, 1.0, 0.0});
}

TEST(Ortho, WorksInTheViewsOwnPlane) {
    // Front: the plane's axes are +X and +Z.
    expect_point(ortho({0.0, 0.0, 0.0}, {1.0, 0.0, 3.0}, plane_for(StandardView::Front)),
                 {0.0, 0.0, 3.0});
    // Right: +Y and +Z.
    expect_point(ortho({0.0, 0.0, 0.0}, {0.0, 4.0, 1.0}, plane_for(StandardView::Right)),
                 {0.0, 4.0, 0.0});
}

TEST(Ortho, TieGoesAlongXAndNoMoveStaysPut) {
    const ConstructionPlane top = plane_for(StandardView::Top);
    const Point3 from{.x = 1.0, .y = 1.0, .z = 0.0};
    expect_point(ortho(from, {3.0, 3.0, 0.0}, top), {3.0, 1.0, 0.0});
    expect_point(ortho(from, from, top), from);
}

TEST(GridLines, CountsEachKindInOrder) {
    const std::vector<GridLine> lines = grid_lines(plane_for(StandardView::Top));
    ASSERT_EQ(lines.size(), 402U);
    const auto count = [&lines](GridLineKind kind) {
        return std::ranges::count(lines, kind, &GridLine::kind);
    };
    EXPECT_EQ(count(GridLineKind::Minor), 360);
    EXPECT_EQ(count(GridLineKind::Major), 40);
    EXPECT_EQ(count(GridLineKind::XAxis), 1);
    EXPECT_EQ(count(GridLineKind::YAxis), 1);
    EXPECT_TRUE(std::ranges::is_sorted(lines, {}, &GridLine::kind));
}

// Every line crosses the 200 mm square edge to edge; a major line lies on
// a multiple of 10 mm, a minor line on no multiple of 10 mm.
TEST(GridLines, SpanTheSquareOnTheirSpacing) {
    for (const GridLine& line : grid_lines(plane_for(StandardView::Top))) {
        EXPECT_NEAR(line.from.z, 0.0, kTolerance);
        EXPECT_NEAR(line.to.z, 0.0, kTolerance);
        const bool along_x = std::abs(line.from.y - line.to.y) < kTolerance;
        const double run = along_x ? line.to.x - line.from.x : line.to.y - line.from.y;
        EXPECT_NEAR(run, 2.0 * kGridHalfSize, kTolerance);
        const double place = along_x ? line.from.y : line.from.x;
        const double tens = std::remainder(place, 10.0);
        switch (line.kind) {
            case GridLineKind::Minor:
                EXPECT_GT(std::abs(tens), 0.5);
                break;
            case GridLineKind::Major:
                EXPECT_NEAR(tens, 0.0, kTolerance);
                EXPECT_GT(std::abs(place), 5.0);
                break;
            case GridLineKind::XAxis:
            case GridLineKind::YAxis:
                EXPECT_NEAR(place, 0.0, kTolerance);
                break;
        }
    }
}

// The axes are the plane's own: in Front, x along +X and y along +Z.
TEST(GridLines, AxesFollowThePlane) {
    const std::vector<GridLine> lines = grid_lines(plane_for(StandardView::Front));
    ASSERT_GE(lines.size(), 2U);
    const GridLine& x_axis = lines.at(lines.size() - 2);
    const GridLine& y_axis = lines.back();
    ASSERT_EQ(x_axis.kind, GridLineKind::XAxis);
    ASSERT_EQ(y_axis.kind, GridLineKind::YAxis);
    expect_point(x_axis.from, {-kGridHalfSize, 0.0, 0.0});
    expect_point(x_axis.to, {kGridHalfSize, 0.0, 0.0});
    expect_point(y_axis.from, {0.0, 0.0, -kGridHalfSize});
    expect_point(y_axis.to, {0.0, 0.0, kGridHalfSize});
}

}  // namespace
}  // namespace lilivy::core
