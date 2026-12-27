// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/sweep.hpp"

#include <gtest/gtest.h>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <gp_Pnt.hxx>

#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <string>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;
using core::Vector3;

constexpr double kPi = std::numbers::pi;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
// Volumes agree with their formulas to this, relative to the volume.
constexpr double kRelative = 1e-4;
constexpr Point3 kOrigin{0.0, 0.0, 0.0};
constexpr Vector3 kUp{0.0, 0.0, 1.0};
constexpr Vector3 kAlongY{0.0, 1.0, 0.0};

/// `shape`, which the test expects to have been made.
Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.value_or(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}).value());
}

void expect_rejected(const std::expected<Shape, GeometryError>& result) {
    ASSERT_FALSE(result.has_value()) << "a shape was made";
    EXPECT_EQ(result.error().kind, GeometryErrorKind::InvalidArgument)
        << result.error().message.text();
}

/// How many solids `shape` holds.
int solids_in(const Shape& shape) {
    int count = 0;
    for (TopExp_Explorer solid{detail::ShapeAccess::occt(shape), TopAbs_SOLID}; solid.More();
         solid.Next()) {
        ++count;
    }
    return count;
}

/// That `shape` was made, is one solid, and encloses `expected` mm³.
void expect_solid_of_volume(const std::expected<Shape, GeometryError>& shape, double expected) {
    ASSERT_TRUE(shape.has_value()) << shape.error().message.text();
    EXPECT_EQ(solids_in(*shape), 1);
    const auto cubic_millimetres = volume(*shape);
    ASSERT_TRUE(cubic_millimetres.has_value()) << cubic_millimetres.error().message.text();
    EXPECT_NEAR(*cubic_millimetres, expected, expected * kRelative);
}

/// How far `point` is from `shape`.
double distance_from(const Shape& shape, const Point3& point) {
    const BRepExtrema_DistShapeShape distance{
        BRepBuilderAPI_MakeVertex{gp_Pnt{point.x, point.y, point.z}}.Vertex(),
        detail::ShapeAccess::occt(shape)};
    EXPECT_TRUE(distance.IsDone());
    return distance.Value();
}

/// The 2 × 3 mm rectangle with a corner at `corner`, in the plane z =
/// `corner.z`.
Shape rectangle_at(const Point3& corner) {
    return made(make_rectangle(corner, Point3{corner.x + 2.0, corner.y + 3.0, corner.z}));
}

TEST(IsFlatClosedCurve, TellsFlatClosedCurvesFromOthers) {
    EXPECT_TRUE(is_flat_closed_curve(rectangle_at(kOrigin)));
    EXPECT_TRUE(is_flat_closed_curve(made(make_circle(kOrigin, kUp, Millimetres{1.0}))));
    EXPECT_FALSE(is_flat_closed_curve(made(make_line(kOrigin, Point3{1.0, 0.0, 0.0}))));
    const std::array<Point3, 4> bent{
        {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 1.0}, {0.0, 1.0, 0.0}}};
    EXPECT_FALSE(is_flat_closed_curve(made(make_polyline(bent, true))));
    EXPECT_FALSE(
        is_flat_closed_curve(made(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}))));
}

TEST(Extrude, CappedRectangleIsAPrism) {
    expect_solid_of_volume(extrude(rectangle_at(kOrigin), Vector3{0.0, 0.0, 4.0}, true), 24.0);
}

TEST(Extrude, UncappedIsASurface) {
    const Shape surface = made(extrude(rectangle_at(kOrigin), Vector3{0.0, 0.0, 4.0}, false));
    EXPECT_EQ(solids_in(surface), 0);
    const Shape line = made(make_line(kOrigin, Point3{1.0, 0.0, 0.0}));
    EXPECT_EQ(solids_in(made(extrude(line, Vector3{0.0, 0.0, 4.0}, false))), 0);
}

TEST(Extrude, RejectsNoDistanceAnOpenCapAndASolid) {
    const Shape profile = rectangle_at(kOrigin);
    expect_rejected(extrude(profile, Vector3{0.0, 0.0, 0.0}, true));
    expect_rejected(extrude(profile, Vector3{0.0, kNaN, 1.0}, true));
    // Within its own plane: a capped "solid" of no volume.
    expect_rejected(extrude(profile, Vector3{1.0, 0.0, 0.0}, true));
    EXPECT_TRUE(extrude(profile, Vector3{1.0, 0.0, 0.0}, false).has_value());
    expect_rejected(extrude(profile, Vector3{0.0, 0.0, 2 * kModelingExtent.value()}, true));
    expect_rejected(extrude(made(make_line(kOrigin, Point3{1.0, 0.0, 0.0})), kUp, true));
    const std::array<Point3, 3> skew{{{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 1.0}}};
    const std::array<Point3, 4> not_flat{
        {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 1.0}, {0.0, 1.0, 0.0}}};
    expect_rejected(extrude(made(make_polyline(not_flat, true)), kUp, true));
    EXPECT_TRUE(extrude(made(make_polyline(skew, true)), kUp, true).has_value());
    expect_rejected(
        extrude(made(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0})), kUp, false));
}

// A rectangle 1 mm wide and 4 mm tall, 2 mm from the Y axis, turned a full
// turn about it: a tube of radii 2 and 3, 4 tall.
TEST(Revolve, CappedRectangleAboutAnAxisIsAnAnnulus) {
    const Shape profile = made(make_rectangle(Point3{2.0, 0.0, 0.0}, Point3{3.0, 4.0, 0.0}));
    const double annulus = kPi * (9.0 - 4.0) * 4.0;
    expect_solid_of_volume(revolve(profile, kOrigin, kAlongY, 360.0, true), annulus);
    expect_solid_of_volume(revolve(profile, kOrigin, kAlongY, 90.0, true), annulus / 4);
    EXPECT_EQ(solids_in(made(revolve(profile, kOrigin, kAlongY, 360.0, false))), 0);
}

TEST(Revolve, RejectsABadAngleOrAxisAndASolid) {
    const Shape profile = made(make_rectangle(Point3{2.0, 0.0, 0.0}, Point3{3.0, 4.0, 0.0}));
    expect_rejected(revolve(profile, kOrigin, kAlongY, 0.0, true));
    expect_rejected(revolve(profile, kOrigin, kAlongY, -10.0, true));
    expect_rejected(revolve(profile, kOrigin, kAlongY, 360.5, true));
    expect_rejected(revolve(profile, kOrigin, kAlongY, kNaN, true));
    // About an axis normal to the circle's plane, the disc turns within it.
    const Shape flat = made(make_circle(Point3{5.0, 0.0, 0.0}, kUp, Millimetres{1.0}));
    expect_rejected(revolve(flat, kOrigin, kUp, 90.0, true));
    expect_rejected(revolve(profile, kOrigin, Vector3{0.0, 0.0, 0.0}, 90.0, true));
    expect_rejected(revolve(profile, Point3{kNaN, 0.0, 0.0}, kAlongY, 90.0, true));
    expect_rejected(revolve(made(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0})),
                            kOrigin, kAlongY, 90.0, true));
}

// A circle of radius 1 carried round a circle of radius 10: a torus,
// 2π²Rr².
TEST(Sweep1, CircleAlongACircleIsATorus) {
    const Shape rail = made(make_circle(kOrigin, kUp, Millimetres{10.0}));
    const std::array<Shape, 1> profiles{
        made(make_circle(Point3{10.0, 0.0, 0.0}, kAlongY, Millimetres{1.0}))};
    expect_solid_of_volume(sweep1(rail, profiles, true), 2 * kPi * kPi * 10.0);
    EXPECT_EQ(solids_in(made(sweep1(rail, profiles, false))), 0);
}

TEST(Sweep1, RejectsASolidRailNoProfileAndAnOpenCap) {
    const Shape circle = made(make_circle(Point3{10.0, 0.0, 0.0}, kAlongY, Millimetres{1.0}));
    const Shape rail = made(make_circle(kOrigin, kUp, Millimetres{10.0}));
    const std::array<Shape, 1> profiles{circle};
    expect_rejected(sweep1(made(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0})),
                           profiles, true));
    expect_rejected(sweep1(rail, {}, false));
    const std::array<Shape, 1> open{
        made(make_arc(Point3{9.0, 0.0, 0.0}, Point3{10.0, 0.0, 1.0}, Point3{11.0, 0.0, 0.0}))};
    expect_rejected(sweep1(rail, open, true));
    EXPECT_TRUE(sweep1(rail, open, false).has_value());
}

// The ring-shank case: two concentric circles of different radii and
// heights, and a circular profile whose edge touches both. Swept, the
// surface carries both rails all the way round, within the modeling
// tolerance, and capped it is the torus about the profile's centre.
TEST(Sweep2, ShankProfileKeepsTouchingBothRails) {
    constexpr double kInner = 10.0;
    constexpr double kOuter = 12.0;
    constexpr double kRise = 2.0;
    const Shape rail = made(make_circle(kOrigin, kUp, Millimetres{kInner}));
    const Shape guide = made(make_circle(Point3{0.0, 0.0, kRise}, kUp, Millimetres{kOuter}));
    // Through (10, 0, 0) and (12, 0, 2), in the plane y = 0.
    const Shape profile =
        made(make_circle(Point3{11.0, 0.0, 1.0}, kAlongY, Millimetres{std::sqrt(2.0)}));

    const Shape swept = made(sweep2(rail, guide, profile, false));
    constexpr int kSamples = 24;
    for (int sample = 0; sample < kSamples; ++sample) {
        const double angle = 2 * kPi * sample / kSamples;
        const Point3 on_rail{kInner * std::cos(angle), kInner * std::sin(angle), 0.0};
        const Point3 on_guide{kOuter * std::cos(angle), kOuter * std::sin(angle), kRise};
        EXPECT_LT(distance_from(swept, on_rail), kModelingTolerance.value()) << angle;
        EXPECT_LT(distance_from(swept, on_guide), kModelingTolerance.value()) << angle;
    }
    expect_solid_of_volume(sweep2(rail, guide, profile, true), 2 * kPi * kPi * 11.0 * 2.0);
}

// Where the second rail turns the profile, which one rail does not: a
// circle swept up a straight rail, its far side held to a helix about the
// rail, is a twisted tube that carries the helix (to within 0.01 mm: the
// kernel approximates a surface that twists, and strays about 2 µm from
// the helix). Swept along the rail
// alone, the circle would rise straight and miss the helix.
TEST(Sweep2, SecondRailTurnsTheProfile) {
    constexpr double kRadius = 2.0;
    constexpr double kPitch = 8.0;  // Of a whole turn; the helix makes half.
    constexpr double kNear = 0.01;
    constexpr int kPoints = 9;
    std::array<Point3, kPoints> helix{};
    for (std::size_t index = 0; index < helix.size(); ++index) {
        const double turned = kPi * static_cast<double>(index) / (kPoints - 1);
        helix.at(index) = Point3{kRadius * std::cos(turned), kRadius * std::sin(turned),
                                 kPitch * turned / (2 * kPi)};
    }
    const Shape rail = made(make_line(kOrigin, Point3{0.0, 0.0, kPitch / 2}));
    const Shape guide = made(make_interpolated_curve(helix, false));
    // Through (0, 0, 0) on the rail and (2, 0, 0) on the helix.
    const Shape profile = made(make_circle(Point3{1.0, 0.0, 0.0}, kUp, Millimetres{1.0}));

    const Shape swept = made(sweep2(rail, guide, profile, false));
    // Three points inside the ends: distances to a twisted surface are slow.
    for (const Point3& point : {helix.at(2), helix.at(4), helix.at(6)}) {
        EXPECT_LT(distance_from(swept, point), kNear)
            << point.x << ", " << point.y << ", " << point.z;
    }
    const std::array<Shape, 1> profiles{profile};
    const Shape straight = made(sweep1(rail, profiles, false));
    EXPECT_GT(distance_from(straight, helix.at(kPoints / 2)), 1.0);
}

// Where the rails draw apart the profile grows: a circle spanning a
// straight rail and a line leaning away from it doubles its diameter over
// the height, a cone-like solid whose section at height z has diameter
// 2 + z / 4, so a volume of ∫ π(2 + z/4)²/4 dz over 0..8 = 56π/3.
TEST(Sweep2, ProfileScalesToTheRails) {
    constexpr double kHeight = 8.0;
    const Shape rail = made(make_line(kOrigin, Point3{0.0, 0.0, kHeight}));
    const Shape guide = made(make_line(Point3{2.0, 0.0, 0.0}, Point3{4.0, 0.0, kHeight}));
    const Shape profile = made(make_circle(Point3{1.0, 0.0, 0.0}, kUp, Millimetres{1.0}));

    const Shape swept = made(sweep2(rail, guide, profile, false));
    constexpr int kSamples = 8;
    for (int sample = 0; sample <= kSamples; ++sample) {
        const double z = kHeight * sample / kSamples;
        EXPECT_LT(distance_from(swept, Point3{2.0 + (z / 4), 0.0, z}), kModelingTolerance.value())
            << z;
    }
    expect_solid_of_volume(sweep2(rail, guide, profile, true), 56 * kPi / 3);
}

TEST(Sweep2, RejectsASolidAnOpenOrBentProfile) {
    const Shape rail = made(make_circle(kOrigin, kUp, Millimetres{10.0}));
    const Shape guide = made(make_circle(kOrigin, kUp, Millimetres{12.0}));
    const Shape box = made(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}));
    const Shape profile = made(make_circle(Point3{11.0, 0.0, 0.0}, kAlongY, Millimetres{1.0}));
    expect_rejected(sweep2(box, guide, profile, false));
    expect_rejected(sweep2(rail, box, profile, false));
    expect_rejected(sweep2(rail, guide, box, false));
    // The kernel would crash on either of these, uncapped as capped.
    const Shape open = made(make_line(Point3{10.0, 0.0, 0.0}, Point3{12.0, 0.0, 0.0}));
    expect_rejected(sweep2(rail, guide, open, false));
    const std::array<Point3, 4> bent{
        {{10.0, 0.0, 0.0}, {12.0, 0.0, 0.0}, {12.0, 1.0, 1.0}, {10.0, 0.0, 1.0}}};
    expect_rejected(sweep2(rail, guide, made(make_polyline(bent, true)), false));
}

// Two equal squares, 4 apart, lofted: the prism between them.
TEST(Loft, TwoEqualRectanglesMakeAPrism) {
    const std::array<Shape, 2> sections{rectangle_at(kOrigin), rectangle_at(Point3{0.0, 0.0, 4.0})};
    expect_solid_of_volume(loft(sections, true), 24.0);
    EXPECT_EQ(solids_in(made(loft(sections, false))), 0);
}

TEST(Loft, RejectsOneSectionASolidAndAnOpenCap) {
    const std::array<Shape, 1> one{rectangle_at(kOrigin)};
    expect_rejected(loft(one, true));
    expect_rejected(loft({}, false));
    const std::array<Shape, 2> with_solid{
        rectangle_at(kOrigin),
        made(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}))};
    expect_rejected(loft(with_solid, false));
    const std::array<Shape, 2> lines{made(make_line(kOrigin, Point3{1.0, 0.0, 0.0})),
                                     made(make_line(Point3{0.0, 0.0, 1.0}, Point3{1.0, 0.0, 1.0}))};
    expect_rejected(loft(lines, true));
    const std::array<Shape, 2> mixed{rectangle_at(kOrigin), lines.back()};
    expect_rejected(loft(mixed, false));
    EXPECT_TRUE(loft(lines, false).has_value());
}

}  // namespace
}  // namespace lilivy::geometry
