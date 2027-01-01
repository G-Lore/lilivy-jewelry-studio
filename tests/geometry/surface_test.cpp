// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/surface.hpp"

#include <gtest/gtest.h>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRep_Builder.hxx>
#include <Geom_BezierSurface.hxx>
#include <NCollection_Array2.hxx>
#include <Standard_Handle.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Ax2.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <array>
#include <cmath>
#include <expected>
#include <limits>
#include <numbers>
#include <utility>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/sweep.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;
using core::Vector3;

constexpr double kPi = std::numbers::pi;

/// How far off the faces a click on the display mesh may land: under the
/// 0.01 mm display deflection.
constexpr double kOffMesh = 0.004;

void expect_point(const Point3& actual, const Point3& expected, double tolerance) {
    EXPECT_NEAR(actual.x, expected.x, tolerance);
    EXPECT_NEAR(actual.y, expected.y, tolerance);
    EXPECT_NEAR(actual.z, expected.z, tolerance);
}

void expect_direction(const Vector3& actual, const Vector3& expected, double tolerance) {
    EXPECT_NEAR(actual.x, expected.x, tolerance);
    EXPECT_NEAR(actual.y, expected.y, tolerance);
    EXPECT_NEAR(actual.z, expected.z, tolerance);
}

Point3 along(const Point3& from, const Vector3& direction, double distance) {
    return {.x = from.x + (distance * direction.x),
            .y = from.y + (distance * direction.y),
            .z = from.z + (distance * direction.z)};
}

Vector3 reversed(const Vector3& vector) { return {.x = -vector.x, .y = -vector.y, .z = -vector.z}; }

// On a torus of major radius R and minor r about the Z axis, the point at
// angles (θ about the axis, φ about the tube) is ((R + r cos φ) cos θ,
// (R + r cos φ) sin θ, r sin φ), and its outward normal (cos φ cos θ,
// cos φ sin θ, sin φ). From a point just off the surface on either side,
// and an eye on either side, the exact point and that normal come back:
// on a solid the outside decides, not the eye. (0, 0) lies on both of the
// torus's seams, and φ = π on its inner equator.
TEST(SurfaceFrame, OnATorusTheNormalIsTheAnalyticOne) {
    constexpr double kMajor = 10.0;
    constexpr double kMinor = 3.0;
    const auto torus =
        make_torus(Point3{.x = 0.0, .y = 0.0, .z = 0.0}, Vector3{.x = 0.0, .y = 0.0, .z = 1.0},
                   Millimetres{kMajor}, Millimetres{kMinor});
    ASSERT_TRUE(torus.has_value()) << torus.error().message.text();
    for (const auto& [theta, phi] : {std::pair{0.0, 0.0}, std::pair{kPi / 3.0, 2.0},
                                     std::pair{1.2, kPi}, std::pair{4.0, -0.7}}) {
        SCOPED_TRACE(testing::Message() << "theta " << theta << ", phi " << phi);
        const Vector3 normal{.x = std::cos(phi) * std::cos(theta),
                             .y = std::cos(phi) * std::sin(theta),
                             .z = std::sin(phi)};
        const double reach = kMajor + (kMinor * std::cos(phi));
        const Point3 on{.x = reach * std::cos(theta),
                        .y = reach * std::sin(theta),
                        .z = kMinor * std::sin(phi)};
        for (const double off : {kOffMesh, -kOffMesh}) {
            for (const Vector3& eye : {normal, reversed(normal)}) {
                const auto placed = surface_frame(*torus, along(on, normal, off), eye);
                ASSERT_TRUE(placed.has_value()) << placed.error().message.text();
                expect_point(placed->point, on, 1e-7);
                expect_direction(placed->normal, normal, 1e-9);
            }
        }
    }
}

// A solid's outside is the face's orientation, whatever its surface's own
// normal: a spherical cavity cut in a box is a reversed sphere face, whose
// outward normal points into the cavity, toward its centre, and is so from
// an eye on either side.
TEST(SurfaceFrame, InACavityTheNormalPointsIntoIt) {
    const auto box = make_box(Millimetres{20.0}, Millimetres{20.0}, Millimetres{20.0});
    const auto hole = make_sphere(Point3{.x = 10.0, .y = 10.0, .z = 10.0}, Millimetres{5.0});
    ASSERT_TRUE(box.has_value() && hole.has_value());
    const auto hollow = boolean_difference(*box, std::array{*hole});
    ASSERT_TRUE(hollow.has_value()) << hollow.error().message.text();
    const Vector3 inward{.x = -0.6, .y = 0.0, .z = -0.8};
    const Point3 on{.x = 13.0, .y = 10.0, .z = 14.0};
    for (const Vector3& eye : {inward, reversed(inward)}) {
        const auto placed = surface_frame(*hollow, along(on, inward, kOffMesh), eye);
        ASSERT_TRUE(placed.has_value()) << placed.error().message.text();
        expect_point(placed->point, on, 1e-7);
        expect_direction(placed->normal, inward, 1e-9);
    }
}

// A shape placed by a mirror keeps its outside: on a ball of radius 4
// about (5, 0, 0) mirrored through the YZ plane, so about (-5, 0, 0), the
// normal at (-9, 0, 0) is -X, from either eye.
TEST(SurfaceFrame, UnderAMirrorTheNormalStillPointsOut) {
    const auto ball = make_sphere(Point3{.x = 5.0, .y = 0.0, .z = 0.0}, Millimetres{4.0});
    ASSERT_TRUE(ball.has_value()) << ball.error().message.text();
    gp_Trsf mirror;
    mirror.SetMirror(gp_Ax2{gp_Pnt{0.0, 0.0, 0.0}, gp_Dir{1.0, 0.0, 0.0}});
    const Shape mirrored = detail::ShapeAccess::wrap(
        detail::ShapeAccess::occt(*ball).Moved(TopLoc_Location{mirror}, false));
    const Vector3 outward{.x = -1.0, .y = 0.0, .z = 0.0};
    const Point3 on{.x = -9.0, .y = 0.0, .z = 0.0};
    for (const Vector3& eye : {outward, reversed(outward)}) {
        const auto placed = surface_frame(mirrored, along(on, outward, kOffMesh), eye);
        ASSERT_TRUE(placed.has_value()) << placed.error().message.text();
        expect_point(placed->point, on, 1e-7);
        expect_direction(placed->normal, outward, 1e-9);
    }
}

// An open surface has no outside: the normal faces the eye.
TEST(SurfaceFrame, OnAnOpenSurfaceTheNormalFacesTheEye) {
    const auto edge =
        make_line(Point3{.x = 0.0, .y = 0.0, .z = 0.0}, Point3{.x = 10.0, .y = 0.0, .z = 0.0});
    ASSERT_TRUE(edge.has_value()) << edge.error().message.text();
    const auto sheet = extrude(*edge, Vector3{.x = 0.0, .y = 10.0, .z = 0.0}, false);
    ASSERT_TRUE(sheet.has_value()) << sheet.error().message.text();
    const Point3 near{.x = 3.0, .y = 4.0, .z = kOffMesh};
    const Vector3 up{.x = 0.0, .y = 0.0, .z = 1.0};

    const auto from_above = surface_frame(*sheet, near, Vector3{.x = 0.2, .y = 0.1, .z = 1.0});
    ASSERT_TRUE(from_above.has_value()) << from_above.error().message.text();
    expect_point(from_above->point, Point3{.x = 3.0, .y = 4.0, .z = 0.0}, 1e-9);
    expect_direction(from_above->normal, up, 1e-12);

    const auto from_below = surface_frame(*sheet, near, Vector3{.x = 0.0, .y = 0.0, .z = -2.0});
    ASSERT_TRUE(from_below.has_value()) << from_below.error().message.text();
    expect_direction(from_below->normal, reversed(up), 1e-12);
}

// The faces of one sheet are turned to one side of it over a fold, and a face
// of a solid is of none, whatever else the shape holds.
TEST(SurfaceFrame, TellsWhichSheetAFaceIsOf) {
    const std::array roof{Point3{.x = 0.0, .y = 0.0, .z = 0.0},
                          Point3{.x = 2.0, .y = 5.0, .z = 0.0},
                          Point3{.x = 4.0, .y = 0.0, .z = 0.0}};
    const auto outline = make_polyline(roof, false);
    ASSERT_TRUE(outline.has_value()) << outline.error().message.text();
    const auto sheet = extrude(*outline, Vector3{.x = 0.0, .y = 0.0, .z = 10.0}, false);
    ASSERT_TRUE(sheet.has_value()) << sheet.error().message.text();
    // From one side, so that the two are not both seen from their own.
    const Vector3 eye{.x = 1.0, .y = 0.0, .z = 0.0};
    const auto left = surface_frame(*sheet, Point3{.x = 0.9, .y = 2.6, .z = 5.0}, eye);
    const auto right = surface_frame(*sheet, Point3{.x = 3.1, .y = 2.6, .z = 5.0}, eye);
    ASSERT_TRUE(left.has_value() && right.has_value());
    ASSERT_TRUE(left->sheet.has_value());
    EXPECT_EQ(left->sheet, right->sheet);
    // Both out of the roof, or both into it.
    EXPECT_GT(left->face_normal.y * right->face_normal.y, 0.0);
    EXPECT_LT(left->face_normal.x * right->face_normal.x, 0.0);

    const auto box = make_box(Millimetres{4.0}, Millimetres{4.0}, Millimetres{4.0});
    ASSERT_TRUE(box.has_value()) << box.error().message.text();
    TopoDS_Compound both;
    const BRep_Builder builder;
    builder.MakeCompound(both);
    builder.Add(both, detail::ShapeAccess::occt(*box));
    builder.Add(both, BRepBuilderAPI_MakeEdge{gp_Pnt{9.0, 0.0, 0.0}, gp_Pnt{9.0, 4.0, 0.0}}.Edge());
    const Shape with_an_edge = detail::ShapeAccess::wrap(both);
    EXPECT_FALSE(is_solids(with_an_edge));
    const auto top = surface_frame(with_an_edge, Point3{.x = 2.0, .y = 2.0, .z = 4.1},
                                   Vector3{.x = 0.0, .y = 0.0, .z = -1.0});
    ASSERT_TRUE(top.has_value()) << top.error().message.text();
    EXPECT_FALSE(top->sheet.has_value());
    expect_direction(top->face_normal, Vector3{.x = 0.0, .y = 0.0, .z = 1.0}, 1e-12);
}

// On the edge between two faces of a box, the face that turns more toward
// the eye wins: the one the click saw.
TEST(SurfaceFrame, OnAnEdgeTheFaceTowardTheEyeWins) {
    const auto box = make_box(Millimetres{10.0}, Millimetres{10.0}, Millimetres{10.0});
    ASSERT_TRUE(box.has_value()) << box.error().message.text();
    const Point3 corner_edge{.x = 10.0 + kOffMesh, .y = 5.0, .z = 10.0 + kOffMesh};
    const auto seen_from_above =
        surface_frame(*box, corner_edge, Vector3{.x = 1.0, .y = 0.0, .z = 3.0});
    ASSERT_TRUE(seen_from_above.has_value()) << seen_from_above.error().message.text();
    expect_point(seen_from_above->point, Point3{.x = 10.0, .y = 5.0, .z = 10.0}, 1e-9);
    expect_direction(seen_from_above->normal, Vector3{.x = 0.0, .y = 0.0, .z = 1.0}, 1e-12);
    const auto seen_from_the_side =
        surface_frame(*box, corner_edge, Vector3{.x = 3.0, .y = 0.0, .z = 1.0});
    ASSERT_TRUE(seen_from_the_side.has_value()) << seen_from_the_side.error().message.text();
    expect_direction(seen_from_the_side->normal, Vector3{.x = 1.0, .y = 0.0, .z = 0.0}, 1e-12);
}

// At a sphere's pole, where its parameters meet, the normal is the axis.
TEST(SurfaceFrame, AtASpheresPoleTheNormalIsTheAxis) {
    const auto ball = make_sphere(Point3{.x = 0.0, .y = 0.0, .z = 0.0}, Millimetres{4.0});
    ASSERT_TRUE(ball.has_value()) << ball.error().message.text();
    const auto pole = surface_frame(*ball, Point3{.x = 0.0, .y = 0.0, .z = 4.0 + kOffMesh},
                                    Vector3{.x = 0.0, .y = 0.0, .z = 1.0});
    ASSERT_TRUE(pole.has_value()) << pole.error().message.text();
    expect_point(pole->point, Point3{.x = 0.0, .y = 0.0, .z = 4.0}, 1e-9);
    expect_direction(pole->normal, Vector3{.x = 0.0, .y = 0.0, .z = 1.0}, 1e-6);
}

// At a cone's apex the normal is the side's, which on a cone of base
// radius 4 and height 3 has a vertical part of 4/5.
TEST(SurfaceFrame, AtAConesApexTheNormalIsTheSides) {
    const auto cone =
        make_cone(Point3{.x = 0.0, .y = 0.0, .z = 0.0}, Vector3{.x = 0.0, .y = 0.0, .z = 1.0},
                  Millimetres{4.0}, Millimetres{0.0}, Millimetres{3.0});
    ASSERT_TRUE(cone.has_value()) << cone.error().message.text();
    const auto apex = surface_frame(*cone, Point3{.x = 0.0, .y = 0.0, .z = 3.0 + kOffMesh},
                                    Vector3{.x = 0.0, .y = 0.0, .z = 1.0});
    ASSERT_TRUE(apex.has_value()) << apex.error().message.text();
    expect_point(apex->point, Point3{.x = 0.0, .y = 0.0, .z = 3.0}, 1e-9);
    EXPECT_NEAR(std::hypot(apex->normal.x, apex->normal.y, apex->normal.z), 1.0, 1e-12);
    EXPECT_NEAR(apex->normal.z, 0.8, 1e-3);
}

/// The flat patch between four corners, the first two the ends of one side.
TopoDS_Face patch(const std::array<gp_Pnt, 4>& corners) {
    NCollection_Array2<gp_Pnt> poles{1, 2, 1, 2};
    poles.SetValue(1, 1, corners[0]);
    poles.SetValue(2, 1, corners[1]);
    poles.SetValue(1, 2, corners[2]);
    poles.SetValue(2, 2, corners[3]);
    const Handle(Geom_BezierSurface) surface = new Geom_BezierSurface{poles};
    return BRepBuilderAPI_MakeFace{surface, 1e-7}.Face();
}

// A triangle drawn as a patch of four sides has one side all at one corner,
// where the surface runs in one direction only and has no normal: a click
// there is refused, and the plate a tenth of a millimetre behind it, which
// has one, does not stand in. Beside the corner the triangle has its own.
TEST(SurfaceFrame, WhereTheNearestFaceHasNoNormalAClickIsRefused) {
    TopoDS_Compound both;
    const BRep_Builder builder;
    builder.MakeCompound(both);
    builder.Add(both, patch({gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{4.0, 0.0, 0.0},
                             gp_Pnt{0.0, 4.0, 0.0}}));
    builder.Add(both, patch({gp_Pnt{-4.0, -4.0, -0.1}, gp_Pnt{4.0, -4.0, -0.1},
                             gp_Pnt{-4.0, 4.0, -0.1}, gp_Pnt{4.0, 4.0, -0.1}}));
    const Shape shape = detail::ShapeAccess::wrap(both);
    const Vector3 up{.x = 0.0, .y = 0.0, .z = 1.0};

    const auto beside = surface_frame(shape, Point3{.x = 1.0, .y = 1.0, .z = kOffMesh}, up);
    ASSERT_TRUE(beside.has_value()) << beside.error().message.text();
    expect_point(beside->point, Point3{.x = 1.0, .y = 1.0, .z = 0.0}, 1e-9);
    expect_direction(beside->normal, up, 1e-12);

    const auto corner = surface_frame(shape, Point3{.x = 0.0, .y = 0.0, .z = kOffMesh}, up);
    ASSERT_FALSE(corner.has_value());
    EXPECT_EQ(corner.error().kind, GeometryErrorKind::KernelFailure);
    EXPECT_EQ(corner.error().message.text(), "the surface has no normal at the point");
}

TEST(SurfaceFrame, RefusesACurveABadPointOrNoEye) {
    const Point3 origin{.x = 0.0, .y = 0.0, .z = 0.0};
    const Vector3 up{.x = 0.0, .y = 0.0, .z = 1.0};
    const auto line = make_line(origin, Point3{.x = 5.0, .y = 0.0, .z = 0.0});
    ASSERT_TRUE(line.has_value()) << line.error().message.text();
    const auto on_line = surface_frame(*line, origin, up);
    ASSERT_FALSE(on_line.has_value());
    EXPECT_EQ(on_line.error().kind, GeometryErrorKind::InvalidArgument);

    const auto ball = make_sphere(origin, Millimetres{4.0});
    ASSERT_TRUE(ball.has_value()) << ball.error().message.text();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto nowhere = surface_frame(*ball, Point3{.x = nan, .y = 0.0, .z = 0.0}, up);
    ASSERT_FALSE(nowhere.has_value());
    EXPECT_EQ(nowhere.error().kind, GeometryErrorKind::InvalidArgument);
    const auto blind = surface_frame(*ball, Point3{.x = 0.0, .y = 0.0, .z = 4.0},
                                     Vector3{.x = 0.0, .y = 0.0, .z = 0.0});
    ASSERT_FALSE(blind.has_value());
    EXPECT_EQ(blind.error().kind, GeometryErrorKind::InvalidArgument);
}

}  // namespace
}  // namespace lilivy::geometry
