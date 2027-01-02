// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/render_mesh.hpp"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_NurbsConvert.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GeomConvert.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_BezierSurface.hxx>
#include <Geom_RectangularTrimmedSurface.hxx>
#include <Geom_SphericalSurface.hxx>
#include <Geom_Surface.hxx>
#include <Geom_SurfaceOfLinearExtrusion.hxx>
#include <NCollection_Array1.hxx>
#include <NCollection_Array2.hxx>
#include <Poly_Triangle.hxx>
#include <Poly_Triangulation.hxx>
#include <Precision.hxx>
#include <Standard_Handle.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <numbers>
#include <span>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include "creases.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/gem.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/mesh_import.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/setting.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tessellate.hpp"
#include "make_handle.hpp"
#include "render_mesh_checks.hpp"
#include "shape_access.hpp"
#include "surface_folds.hpp"

namespace lilivy::geometry {
namespace {

using core::Degrees;
using core::Millimetres;
using core::Point3;
using core::Vector3;
using detail::RenderMeshCheck;

/// How far a unit normal in single precision may stand from the true one.
constexpr double kUnitNear = 1e-6;

constexpr Vector3 kUp{.x = 0.0, .y = 0.0, .z = 1.0};
constexpr Point3 kOrigin{.x = 0.0, .y = 0.0, .z = 0.0};

/// `shape`, which the test expects to have been made.
Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.value_or(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}).value());
}

core::Mesh mesh_of(const Shape& shape, const RenderMeshOptions& options = {}) {
    auto mesh = render_mesh(shape, options, Interrupt::never());
    EXPECT_TRUE(mesh.has_value()) << mesh.error().message.text();
    return mesh.value_or(core::Mesh{});
}

Vector3 between(const Point3& from, const Point3& to) {
    return {.x = to.x - from.x, .y = to.y - from.y, .z = to.z - from.z};
}

double dot(const Vector3& a, const Vector3& b) { return (a.x * b.x) + (a.y * b.y) + (a.z * b.z); }

double length(const Vector3& v) { return std::sqrt(dot(v, v)); }

Vector3 unit(const Vector3& v) {
    const double by = length(v);
    return {.x = v.x / by, .y = v.y / by, .z = v.z / by};
}

Vector3 cross(const Vector3& a, const Vector3& b) {
    return {.x = (a.y * b.z) - (a.z * b.y),
            .y = (a.z * b.x) - (a.x * b.z),
            .z = (a.x * b.y) - (a.y * b.x)};
}

/// How far apart two unit vectors' ends are: their angle, when small.
double apart(const Vector3& a, const Vector3& b) {
    return length({.x = a.x - b.x, .y = a.y - b.y, .z = a.z - b.z});
}

Vector3 normal_at(const core::Mesh& mesh, std::size_t index) {
    const core::Vec3f& normal = mesh.normals.at(index);
    return {.x = static_cast<double>(normal.x),
            .y = static_cast<double>(normal.y),
            .z = static_cast<double>(normal.z)};
}

/// The right-hand normal of the triangle, its length twice its area.
Vector3 facing(const core::Mesh& mesh, const std::array<std::uint32_t, 3>& triangle) {
    const Point3& corner = mesh.positions.at(triangle[0]);
    return cross(between(corner, mesh.positions.at(triangle[1])),
                 between(corner, mesh.positions.at(triangle[2])));
}

/// That `mesh` has triangles, a unit normal per position, and each
/// triangle's corners' normals on the side it winds toward.
void expect_sound(const core::Mesh& mesh) {
    ASSERT_FALSE(mesh.triangles.empty());
    ASSERT_EQ(mesh.normals.size(), mesh.positions.size());
    std::size_t against = 0;
    std::size_t not_unit = 0;
    for (std::size_t index = 0; index < mesh.normals.size(); ++index) {
        not_unit += std::abs(length(normal_at(mesh, index)) - 1.0) > kUnitNear ? 1U : 0U;
    }
    for (const auto& triangle : mesh.triangles) {
        const Vector3 face = facing(mesh, triangle);
        // At a pole or along a seam the kernel leaves a triangle of no area,
        // its corners two points or in a line: it winds toward nothing.
        if (length(face) < 1e-12) {
            continue;
        }
        against += std::ranges::any_of(triangle,
                                       [&](std::uint32_t corner) {
                                           return dot(face, normal_at(mesh, corner)) <= 0.0;
                                       })
                       ? 1U
                       : 0U;
    }
    EXPECT_EQ(not_unit, 0U) << "normals are not of unit length";
    EXPECT_EQ(against, 0U) << "triangles wind away from their normals";
}

/// That every triangle of `mesh` is flat: its corners' normals its own.
void expect_flat(const core::Mesh& mesh) {
    double worst = 0.0;
    for (const auto& triangle : mesh.triangles) {
        const Vector3 face = unit(facing(mesh, triangle));
        for (const std::uint32_t corner : triangle) {
            worst = std::max(worst, apart(face, normal_at(mesh, corner)));
        }
    }
    EXPECT_LT(worst, 1e-5);
}

std::size_t face_count(const Shape& shape) {
    std::size_t count = 0;
    for (TopExp_Explorer faces{detail::ShapeAccess::occt(shape), TopAbs_FACE}; faces.More();
         faces.Next()) {
        ++count;
    }
    return count;
}

/// The furthest a normal of the ball about `centre` stands from its radius.
double worst_on_ball(const core::Mesh& mesh, const Point3& centre) {
    double worst = 0.0;
    for (std::size_t index = 0; index < mesh.positions.size(); ++index) {
        worst = std::max(
            worst, apart(unit(between(centre, mesh.positions.at(index))), normal_at(mesh, index)));
    }
    return worst;
}

/// A cube of side 10 on the origin with a hole of radius 2 down through its
/// middle, whose wall is a cylinder reversed within the solid.
Shape drilled_cube() {
    const Shape cube = made(make_box(Millimetres{10.0}, Millimetres{10.0}, Millimetres{10.0}));
    const std::array drill{made(
        make_cylinder({.x = 5.0, .y = 5.0, .z = -1.0}, kUp, Millimetres{2.0}, Millimetres{12.0}))};
    return made(boolean_difference(cube, drill));
}

/// An oval cabochon of 8 by 6 mm, whose dome is one spline surface.
Shape oval_dome() {
    const auto stone =
        core::Gem::make(core::Cut::OvalCabochon,
                        core::GemSize::length_width(Millimetres{8.0}, Millimetres{6.0}).value(),
                        core::GemMaterial::Diamond, core::Frame::world());
    return made(make_gem(stone.value()));
}

// The poles are where a sphere's surface loses one of its two directions:
// the normal there is the radius too, not the mean of the triangles about it.
TEST(RenderMesh, SphereNormalsAreRadial) {
    const Point3 centre{.x = 3.0, .y = -2.0, .z = 1.0};
    const core::Mesh mesh = mesh_of(made(make_sphere(centre, Millimetres{2.0})));
    expect_sound(mesh);
    EXPECT_LT(worst_on_ball(mesh, centre), kUnitNear);
}

// An oval cabochon's dome is a spline surface, which has no exact pole:
// at its top the normal still points straight up.
TEST(RenderMesh, ASplineDomesTopPointsUp) {
    const core::Mesh mesh = mesh_of(oval_dome());
    expect_sound(mesh);
    const auto box = core::bounds(mesh);
    ASSERT_TRUE(box.has_value());
    std::size_t tops = 0;
    for (std::size_t index = 0; index < mesh.positions.size(); ++index) {
        if (mesh.positions.at(index).z > box->max.z - 1e-7) {
            ++tops;
            EXPECT_LT(apart(normal_at(mesh, index), kUp), 1e-4);
        }
    }
    EXPECT_GT(tops, 0U);
}

/// A ball of radius 2 about the origin as one spline face, its knots spread
/// `stretch` times as wide, and the control points of its poles moved up and
/// down by `noise`, in turn.
Shape spline_ball(double stretch, double noise) {
    const Handle(Geom_BSplineSurface) surface =
        GeomConvert::SurfaceToBSplineSurface(new Geom_SphericalSurface{gp_Ax3{}, 2.0});
    for (int pole = 1; pole <= surface->NbUPoles(); ++pole) {
        for (const int end : {1, surface->NbVPoles()}) {
            const double by = pole % 2 == 0 ? noise : -noise;
            surface->SetPole(pole, end, surface->Pole(pole, end).Translated(gp_Vec{0.0, 0.0, by}));
        }
    }
    for (int knot = surface->NbUKnots(); knot >= 1; --knot) {
        surface->SetUKnot(knot, surface->UKnot(knot) * stretch);
    }
    for (int knot = surface->NbVKnots(); knot >= 1; --knot) {
        surface->SetVKnot(knot, surface->VKnot(knot) * stretch);
    }
    return detail::ShapeAccess::wrap(BRepBuilderAPI_MakeFace{surface, 1e-5}.Face());
}

// How a surface is measured is not its shape: a file in another unit can
// give a small face a very wide range of parameters, over which each
// derivative is tiny, and its normals are its own all the same, at its poles
// too. The kernel's own estimate turns a pole's inward at 100 times.
TEST(RenderMesh, AWideRangeOfParametersKeepsTheSurfacesNormals) {
    for (const double stretch : {1.0, 100.0, 1e5}) {
        SCOPED_TRACE(stretch);
        const core::Mesh mesh = mesh_of(spline_ball(stretch, 0.0));
        expect_sound(mesh);
        EXPECT_LT(worst_on_ball(mesh, kOrigin), 1e-4);
    }
}

// A pole that is not quite one point, as a file can hold, has a normal made
// of its rounding, another at every parameter: the surface's just inside it
// is taken. The slivers between the points of the pole itself, a millionth
// of a millimetre wide, are noise too, and never seen.
TEST(RenderMesh, ANearlyCollapsedPoleTakesTheNormalBesideIt) {
    constexpr double kSeen = 1e-5;
    for (const double noise : {1e-8, 1e-7, 1e-6}) {
        SCOPED_TRACE(noise);
        const core::Mesh mesh = mesh_of(spline_ball(1.0, noise));
        std::size_t seen = 0;
        double worst = 0.0;
        for (const auto& triangle : mesh.triangles) {
            if (length(facing(mesh, triangle)) < kSeen) {
                continue;
            }
            ++seen;
            for (const std::uint32_t corner : triangle) {
                worst = std::max(worst, apart(unit(between(kOrigin, mesh.positions.at(corner))),
                                              normal_at(mesh, corner)));
            }
        }
        EXPECT_GT(seen, 1000U);
        EXPECT_LT(worst, 0.01);
    }
}

// A quarter of a round wall whose last two rows of control points are one:
// along that whole edge the surface has no speed upward, but the edge is no
// point, and its normals are the wall's.
TEST(RenderMesh, AnEdgeWhereTheSurfaceStopsKeepsItsNormals) {
    constexpr double kRadius = 2.0;
    NCollection_Array2<gp_Pnt> poles{1, 3, 1, 3};
    NCollection_Array2<double> weights{1, 3, 1, 3};
    const std::array corners{gp_Pnt{kRadius, 0.0, 0.0}, gp_Pnt{kRadius, kRadius, 0.0},
                             gp_Pnt{0.0, kRadius, 0.0}};
    const std::array heights{0.0, 3.0, 3.0};
    for (int along = 1; along <= 3; ++along) {
        for (int up = 1; up <= 3; ++up) {
            const gp_Vec by{0.0, 0.0, heights.at(static_cast<std::size_t>(up - 1))};
            poles.SetValue(along, up,
                           corners.at(static_cast<std::size_t>(along - 1)).Translated(by));
            weights.SetValue(along, up, along == 2 ? 1.0 / std::numbers::sqrt2 : 1.0);
        }
    }
    const Handle(Geom_BezierSurface) wall = new Geom_BezierSurface{poles, weights};
    const core::Mesh mesh =
        mesh_of(detail::ShapeAccess::wrap(BRepBuilderAPI_MakeFace{wall, 1e-5}.Face()));
    expect_sound(mesh);
    double worst = 0.0;
    for (std::size_t index = 0; index < mesh.positions.size(); ++index) {
        const Point3& at = mesh.positions.at(index);
        worst =
            std::max(worst, apart(unit({.x = at.x, .y = at.y, .z = 0.0}), normal_at(mesh, index)));
    }
    EXPECT_LT(worst, 1e-5);
}

// A disc drawn as one patch of four sides: at each corner one side runs on
// into the next, so the surface's two directions are parallel there. A pole
// a millionth of a millimetre out, as a file rounds it, has them cross the
// wrong way at one corner, and that corner still faces as the rest does.
TEST(RenderMesh, ACornerWhereTwoSidesRunOnFacesAsTheRest) {
    constexpr double kOut = 1e-6;
    NCollection_Array2<gp_Pnt> poles{1, 3, 1, 3};
    poles.SetValue(1, 1, gp_Pnt{1.0, 0.0, 0.0});
    poles.SetValue(2, 1, gp_Pnt{1.0, 1.0, 0.0});
    poles.SetValue(3, 1, gp_Pnt{0.0, 1.0, 0.0});
    poles.SetValue(1, 2, gp_Pnt{1.0 + kOut, -1.0, 0.0});
    poles.SetValue(2, 2, gp_Pnt{0.0, 0.0, 0.0});
    poles.SetValue(3, 2, gp_Pnt{-1.0, 1.0, 0.0});
    poles.SetValue(1, 3, gp_Pnt{0.0, -1.0, 0.0});
    poles.SetValue(2, 3, gp_Pnt{-1.0, -1.0, 0.0});
    poles.SetValue(3, 3, gp_Pnt{-1.0, 0.0, 0.0});
    const Handle(Geom_BezierSurface) disc = new Geom_BezierSurface{poles};
    const core::Mesh mesh =
        mesh_of(detail::ShapeAccess::wrap(BRepBuilderAPI_MakeFace{disc, 1e-5}.Face()));
    expect_sound(mesh);
    for (std::size_t index = 0; index < mesh.positions.size(); ++index) {
        EXPECT_LT(apart(kUp, normal_at(mesh, index)), 1e-5) << "at position " << index;
    }
}

// A round prong is a cylinder that runs into a half ball: where the two
// faces meet, each one's normals are the other's, so no line shows. The
// mean of each face's own triangles tilts the ball's by half a step.
TEST(RenderMesh, NormalsAgreeAlongASmoothSeam) {
    constexpr double kRadius = 0.5;
    constexpr double kSeam = 2.5;
    const core::ProngPlacement placement{.foot = kOrigin,
                                         .seat = {.x = 0.0, .y = 0.0, .z = 1.0},
                                         .tip = {.x = 0.0, .y = 0.0, .z = kSeam + kRadius},
                                         .axis = kUp};
    const core::Mesh mesh =
        mesh_of(made(make_prong(placement, Millimetres{2.0 * kRadius}, core::ProngTip::Round)));
    expect_sound(mesh);
    std::vector<std::size_t> seam;
    for (std::size_t index = 0; index < mesh.positions.size(); ++index) {
        if (std::abs(mesh.positions.at(index).z - kSeam) < 1e-7) {
            seam.push_back(index);
        }
    }
    std::size_t pairs = 0;
    double worst = 0.0;
    for (const std::size_t one : seam) {
        for (const std::size_t other : seam) {
            if (one < other &&
                length(between(mesh.positions.at(one), mesh.positions.at(other))) < 1e-7) {
                ++pairs;
                worst = std::max(worst, apart(normal_at(mesh, one), normal_at(mesh, other)));
            }
        }
    }
    // Every node of the circle is in both faces.
    EXPECT_GE(pairs, 36U);
    EXPECT_LT(worst, kUnitNear);
}

// A hole's wall is a cylinder whose outside is the metal: reversed, its
// normals point to the hole's axis.
TEST(RenderMesh, AReversedFacePointsOutOfTheSolid) {
    const core::Mesh mesh = mesh_of(drilled_cube());
    expect_sound(mesh);
    std::size_t walls = 0;
    double worst = 0.0;
    for (std::size_t index = 0; index < mesh.positions.size(); ++index) {
        const Vector3 normal = normal_at(mesh, index);
        const Point3& at = mesh.positions.at(index);
        const Vector3 inward{.x = 5.0 - at.x, .y = 5.0 - at.y, .z = 0.0};
        if (std::abs(length(inward) - 2.0) < 1e-6 && std::abs(normal.z) < 0.5) {
            ++walls;
            worst = std::max(worst, apart(normal, unit(inward)));
        }
    }
    EXPECT_GE(walls, 72U);
    EXPECT_LT(worst, kUnitNear);
}

// A shape placed by a mirror, or by a turn, keeps its outside.
TEST(RenderMesh, APlacedShapePointsOutward) {
    gp_Trsf mirror;
    mirror.SetMirror(gp_Ax2{gp_Pnt{0.0, 0.0, 0.0}, gp_Dir{1.0, 0.0, 0.0}});
    gp_Trsf turn;
    turn.SetRotation(gp_Ax1{gp_Pnt{0.0, 0.0, 0.0}, gp_Dir{0.0, 0.0, 1.0}}, std::numbers::pi);
    const Shape ball = made(make_sphere({.x = 5.0, .y = 0.0, .z = 0.0}, Millimetres{2.0}));
    const Shape drilled = drilled_cube();
    for (const gp_Trsf& placement : {mirror, turn}) {
        const auto placed = [&placement](const Shape& shape) {
            return detail::ShapeAccess::wrap(
                detail::ShapeAccess::occt(shape).Moved(TopLoc_Location{placement}, false));
        };
        const core::Mesh mesh = mesh_of(placed(ball));
        expect_sound(mesh);
        EXPECT_LT(worst_on_ball(mesh, {.x = -5.0, .y = 0.0, .z = 0.0}), kUnitNear);
        expect_sound(mesh_of(placed(drilled)));
    }
}

/// `shape` as a file from Rhino has it, every surface a spline.
Shape as_splines(const Shape& shape) {
    return detail::ShapeAccess::wrap(
        BRepBuilderAPI_NurbsConvert{detail::ShapeAccess::occt(shape)}.Shape());
}

// A cone has another normal on every side of its apex. Theirs all round is
// taken there, the axis, whichever end of its parameters the apex is and
// however sharp it is; the side's own everywhere else.
TEST(RenderMesh, AConesApexPointsAlongItsAxis) {
    constexpr double kFoot = 3.0;
    for (const double height : {1.0, 3.3, 12.0}) {
        for (const bool up : {true, false}) {
            const Shape cone = made(make_cone(kOrigin, kUp, Millimetres{up ? kFoot : 0.0},
                                              Millimetres{up ? 0.0 : kFoot}, Millimetres{height}));
            for (const Shape& shape : {cone, as_splines(cone)}) {
                SCOPED_TRACE(height);
                const core::Mesh mesh = mesh_of(shape);
                expect_sound(mesh);
                const double side = up ? 1.0 : -1.0;
                std::size_t apexes = 0;
                double worst = 0.0;
                for (std::size_t index = 0; index < mesh.positions.size(); ++index) {
                    const Point3& at = mesh.positions.at(index);
                    const double out = std::hypot(at.x, at.y);
                    const Vector3 normal = normal_at(mesh, index);
                    if (out < 1e-6 && std::abs(at.z - (up ? height : 0.0)) < 1e-6) {
                        ++apexes;
                        EXPECT_LT(apart(normal, {.x = 0.0, .y = 0.0, .z = side}), 1e-4);
                    } else if (normal.z * side > 0.0) {
                        worst = std::max(worst, apart(normal, unit({.x = at.x * height,
                                                                    .y = at.y * height,
                                                                    .z = side * out * kFoot})));
                    }
                }
                EXPECT_GT(apexes, 0U);
                EXPECT_LT(worst, 1e-5);
            }
        }
    }
}

TEST(RenderMesh, AGemsFacetsStayFlat) {
    const auto stone = core::Gem::make(core::Cut::RoundBrilliant,
                                       core::GemSize::diameter(Millimetres{6.5}).value(),
                                       core::GemMaterial::Diamond, core::Frame::world());
    ASSERT_TRUE(stone.has_value());
    const core::Mesh mesh = mesh_of(made(make_gem(*stone)));
    expect_sound(mesh);
    expect_flat(mesh);
}

// An imported mesh is a solid of planar triangles: a render shows it as the
// file has it, however round it was meant to be.
TEST(RenderMesh, AnImportedPolyhedronKeepsItsFacets) {
    const core::Mesh octahedron{.positions = {{.x = 2.0, .y = 0.0, .z = 0.0},
                                              {.x = -2.0, .y = 0.0, .z = 0.0},
                                              {.x = 0.0, .y = 2.0, .z = 0.0},
                                              {.x = 0.0, .y = -2.0, .z = 0.0},
                                              {.x = 0.0, .y = 0.0, .z = 2.0},
                                              {.x = 0.0, .y = 0.0, .z = -2.0}},
                                .normals = {},
                                .triangles = {{0, 2, 4},
                                              {2, 1, 4},
                                              {1, 3, 4},
                                              {3, 0, 4},
                                              {2, 0, 5},
                                              {1, 2, 5},
                                              {3, 1, 5},
                                              {0, 3, 5}}};
    const auto imported =
        shape_from_mesh(octahedron, lilivy::core::Message::verbatim("octahedron.stl"),
                        MeshImportOptions{}, Interrupt::never());
    ASSERT_TRUE(imported.has_value()) << imported.error().message.text();
    const core::Mesh mesh = mesh_of(imported->shape);
    EXPECT_EQ(mesh.triangles.size(), 8U);
    expect_sound(mesh);
    expect_flat(mesh);
}

/// The widest angle, in degrees, between the normals at two corners of one
/// triangle of `mesh`.
double widest_step(const core::Mesh& mesh) {
    double widest = 0.0;
    for (const auto& triangle : mesh.triangles) {
        for (std::size_t corner = 0; corner < triangle.size(); ++corner) {
            const double chord =
                apart(normal_at(mesh, triangle.at(corner)),
                      normal_at(mesh, triangle.at((corner + 1) % triangle.size())));
            widest = std::max(widest, 2.0 * std::asin(chord / 2.0) * 180.0 / std::numbers::pi);
        }
    }
    return widest;
}

// The angle bounds the inside of a spline face as well as its edges, where
// the kernel's own default is twice as wide (an oval cabochon's dome then
// steps 39 degrees for 20 asked). The deflection is too coarse to matter.
TEST(RenderMesh, TheAngleBoundsTheInsideOfAFace) {
    constexpr double kAngle = 20.0;
    const std::array shapes{made(make_sphere(kOrigin, Millimetres{1.0})), oval_dome()};
    for (const Shape& shape : shapes) {
        const core::Mesh mesh =
            mesh_of(shape, {.deflection = Millimetres{1.0}, .angular_deflection = Degrees{kAngle}});
        ASSERT_FALSE(mesh.triangles.empty());
        EXPECT_LE(widest_step(mesh), kAngle * 1.5);
    }
}

// The mesh is made on a copy: a shape already drawn coarsely gives the mesh
// it gives undrawn, and one never drawn is left without a triangulation.
TEST(RenderMesh, LeavesTheShapeAndItsDisplayMeshAlone) {
    const auto ball = [] { return made(make_sphere(kOrigin, Millimetres{2.0})); };
    const Shape fresh = ball();
    const core::Mesh expected = mesh_of(fresh);
    for (TopExp_Explorer faces{detail::ShapeAccess::occt(fresh), TopAbs_FACE}; faces.More();
         faces.Next()) {
        TopLoc_Location location;
        EXPECT_TRUE(BRep_Tool::Triangulation(TopoDS::Face(faces.Current()), location).IsNull());
    }
    const Shape drawn = ball();
    ASSERT_TRUE(tessellate(drawn, kRenderDeflection).has_value());
    const auto shown = [&drawn] {
        TopLoc_Location location;
        const TopExp_Explorer faces{detail::ShapeAccess::occt(drawn), TopAbs_FACE};
        return BRep_Tool::Triangulation(TopoDS::Face(faces.Current()), location);
    };
    const auto before = shown();
    ASSERT_FALSE(before.IsNull());
    EXPECT_EQ(mesh_of(drawn).triangles.size(), expected.triangles.size());
    EXPECT_EQ(shown(), before) << "the display's triangulation was replaced";
}

/// The face of `surface`, over all of it.
Shape face_on(const opencascade::handle<Geom_Surface>& surface) {
    BRepBuilderAPI_MakeFace face{surface, Precision::Confusion()};
    EXPECT_TRUE(face.IsDone());
    return detail::ShapeAccess::wrap(face.Face());
}

/// The spline of degree 1 through `points`: a polyline drawn as one curve.
opencascade::handle<Geom_BSplineCurve> polyline_spline(std::span<const gp_Pnt> points) {
    const auto count = static_cast<int>(points.size());
    NCollection_Array1<gp_Pnt> poles(1, count);
    NCollection_Array1<double> knots(1, count);
    NCollection_Array1<int> times(1, count);
    times.Init(1);
    times(1) = 2;
    times(count) = 2;
    for (int index = 1; index <= count; ++index) {
        poles(index) = points[static_cast<std::size_t>(index - 1)];
        knots(index) = index - 1.0;
    }
    return detail::make_handle<Geom_BSplineCurve>(poles, knots, times, 1);
}

/// `curve` moved 3 mm along `way`, as one face: as an extrusion, and as the
/// spline surface a file would hold.
std::array<Shape, 2> extruded(const opencascade::handle<Geom_BSplineCurve>& curve,
                              const gp_Dir& way) {
    const auto swept =
        detail::make_handle_as<Geom_Surface, Geom_SurfaceOfLinearExtrusion>(curve, way);
    const auto part = detail::make_handle_as<Geom_Surface, Geom_RectangularTrimmedSurface>(
        swept, 0.0, 3.0, false);
    return {face_on(part), face_on(GeomConvert::SurfaceToBSplineSurface(part))};
}

/// What part of `mesh`'s area has a normal at a corner more than `degrees` off
/// the triangle's own: lit as if it faced elsewhere. Next to a fold the kernel
/// makes triangles of no size to speak of, which weigh nothing here.
double badly_lit(const core::Mesh& mesh, double degrees) {
    const double most = 2.0 * std::sin(degrees * std::numbers::pi / 360.0);
    double all = 0.0;
    double badly = 0.0;
    for (const auto& triangle : mesh.triangles) {
        const Vector3 face = facing(mesh, triangle);
        const double twice_area = length(face);
        if (!(twice_area > 0.0)) {
            continue;
        }
        all += twice_area;
        const Vector3 own = unit(face);
        badly += std::ranges::any_of(triangle,
                                     [&](std::uint32_t corner) {
                                         return apart(own, normal_at(mesh, corner)) > most;
                                     })
                     ? twice_area
                     : 0.0;
    }
    EXPECT_GT(all, 0.0);
    return badly / all;
}

/// The area of `mesh`'s triangles.
double area_of(const core::Mesh& mesh) {
    double twice = 0.0;
    for (const auto& triangle : mesh.triangles) {
        twice += length(facing(mesh, triangle));
    }
    return twice / 2.0;
}

/// Coarse, as the kernel's mesh of a folded face is many times finer.
constexpr RenderMeshOptions kCoarse{.deflection = Millimetres{0.05}};

/// Coarser still, for the faces that take the kernel longest.
constexpr RenderMeshOptions kRough{.deflection = Millimetres{1.0},
                                   .angular_deflection = Degrees{45.0}};

/// That `mesh` is lit as the flats it is made of. With one normal for both
/// sides of a fold, some thousandths of its area are not.
void expect_lit_flat(const core::Mesh& mesh) { EXPECT_LT(badly_lit(mesh, 0.1), 1e-4); }

// A face folded along a line inside it is two flats, each with its own
// normals up to the fold: one normal per position would shade it round (#179).
TEST(RenderMesh, AFoldInsideAFaceKeepsItsFlats) {
    const std::array corners{gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{2.0, 0.0, 0.0}, gp_Pnt{2.0, 2.0, 0.0},
                             gp_Pnt{3.0, 2.5, 0.0}};
    for (const Shape& shape : extruded(polyline_spline(corners), gp_Dir{0.0, 0.0, 1.0})) {
        ASSERT_EQ(face_count(shape), 1U);
        expect_lit_flat(mesh_of(shape, kCoarse));
    }
}

// Folded both ways, as a pyramid's four sides drawn as one surface.
TEST(RenderMesh, FoldsInBothDirectionsKeepTheirFlats) {
    NCollection_Array2<gp_Pnt> poles(1, 3, 1, 3);
    for (int row = 1; row <= 3; ++row) {
        for (int column = 1; column <= 3; ++column) {
            const double x = row - 2.0;
            const double y = column - 2.0;
            // A hipped roof: each quarter a plane of its own.
            poles(row, column) = gp_Pnt{x, y, -std::abs(x) - std::abs(y)};
        }
    }
    NCollection_Array1<double> knots(1, 3);
    NCollection_Array1<int> times(1, 3);
    for (int index = 1; index <= 3; ++index) {
        knots(index) = index - 1.0;
        times(index) = index == 2 ? 1 : 2;
    }
    expect_lit_flat(mesh_of(face_on(detail::make_handle_as<Geom_Surface, Geom_BSplineSurface>(
                                poles, knots, knots, times, times, 1, 1)),
                            kCoarse));
}

// A join the surface runs through smoothly, or within the degree a file's
// maker takes for smooth, is no fold: the face is meshed as one, with one
// normal along it.
TEST(RenderMesh, ASmoothJoinInsideAFaceIsNotAFold) {
    const double slight = std::tan(0.5 * std::numbers::pi / 180.0);
    const std::array corners{gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{2.0, 0.0, 0.0},
                             gp_Pnt{4.0, 2.0 * slight, 0.0}};
    std::vector<Shape> smooth;
    for (const Shape& shape : extruded(polyline_spline(corners), gp_Dir{0.0, 0.0, 1.0})) {
        smooth.push_back(shape);
    }
    // A cylinder's spline joins its arcs at knots of no derivative in common
    // with them but the direction.
    const Shape rod = made(make_cylinder(kOrigin, kUp, Millimetres{3.0}, Millimetres{8.0}));
    BRepBuilderAPI_NurbsConvert converted{detail::ShapeAccess::occt(rod), true};
    smooth.push_back(detail::ShapeAccess::wrap(converted.Shape()));
    for (const Shape& shape : smooth) {
        ASSERT_TRUE(tessellate(shape, kRenderDeflection).has_value());
        const TopoDS_Shape& meshed = detail::ShapeAccess::occt(shape);
        const auto first_mesh = [&meshed] {
            TopLoc_Location location;
            return BRep_Tool::Triangulation(
                TopoDS::Face(TopExp_Explorer{meshed, TopAbs_FACE}.Current()), location);
        };
        const auto before = first_mesh();
        detail::part_at_creases(meshed, kRenderTriangleCap, Interrupt::never());
        EXPECT_EQ(first_mesh(), before) << "the mesh was parted";
    }
}

// A drop: one closed curve with a period, smooth but for its point, where it
// starts and ends: each side of the face keeps its own normals there.
TEST(RenderMesh, ACornerWhereAClosedFaceStartsIsKept) {
    NCollection_Array1<gp_Pnt> poles(1, 5);
    poles(1) = gp_Pnt{0.0, 0.0, 0.0};
    poles(2) = gp_Pnt{2.0, -2.0, 0.0};
    poles(3) = gp_Pnt{4.0, 0.0, 0.0};
    poles(4) = gp_Pnt{2.0, 2.0, 0.0};
    poles(5) = gp_Pnt{0.0, 0.0, 0.0};
    NCollection_Array1<double> knots(1, 4);
    NCollection_Array1<int> times(1, 4);
    times.Init(1);
    times(1) = 3;
    times(4) = 3;
    for (int index = 1; index <= 4; ++index) {
        knots(index) = index - 1.0;
    }
    const auto drop = detail::make_handle<Geom_BSplineCurve>(poles, knots, times, 2);
    drop->SetPeriodic();
    for (const Shape& shape : extruded(drop, gp_Dir{0.0, 0.0, 1.0})) {
        const core::Mesh mesh = mesh_of(shape);
        expect_sound(mesh);
        // At the point, half the corners face down the page and half up.
        std::size_t up = 0;
        std::size_t down = 0;
        for (std::size_t index = 0; index < mesh.positions.size(); ++index) {
            if (std::abs(mesh.positions.at(index).x) < 1e-9) {
                (mesh.normals.at(index).y > 0.0F ? up : down) += 1;
                EXPECT_NEAR(std::abs(normal_at(mesh, index).y), std::sqrt(0.5), 1e-5);
            }
        }
        EXPECT_GT(up, 0U);
        EXPECT_EQ(up, down);
    }
}

/// The ring `section`, a closed outline in the plane y = 0 drawn as one curve,
/// makes round the z axis: one face, which closes round the axis and round its
/// section.
Shape folded_ring(std::span<const gp_Pnt> section) {
    const TopoDS_Edge edge = BRepBuilderAPI_MakeEdge{polyline_spline(section)}.Edge();
    const TopoDS_Face face =
        BRepBuilderAPI_MakeFace{BRepBuilderAPI_MakeWire{edge}.Wire(), true}.Face();
    BRepPrimAPI_MakeRevol revolved{face, gp_Ax1{gp_Pnt{0.0, 0.0, 0.0}, gp_Dir{0.0, 0.0, 1.0}}};
    return detail::ShapeAccess::wrap(revolved.Shape());
}

// A ring of flat sides and sharp corners in one face, as an outline drawn in
// Rhino and revolved here is: whole, as splines, and with a seat drilled in it,
// its mesh is the ring, and its corners are sharp.
TEST(RenderMesh, AFoldedFaceThatClosesBothWaysIsWhole) {
    const std::array section{gp_Pnt{8.0, 0.0, -2.0}, gp_Pnt{10.0, 0.0, -2.0},
                             gp_Pnt{10.0, 0.0, 2.0}, gp_Pnt{8.0, 0.0, 2.0}, gp_Pnt{8.0, 0.0, -2.0}};
    const Shape ring = folded_ring(section);
    ASSERT_EQ(face_count(ring), 1U);
    BRepBuilderAPI_NurbsConvert converted{detail::ShapeAccess::occt(ring), true};
    const Shape spline = detail::ShapeAccess::wrap(converted.Shape());
    BRepPrimAPI_MakeCylinder drill{gp_Ax2{gp_Pnt{7.0, 0.0, 0.0}, gp_Dir{1.0, 0.0, 0.0}}, 0.8, 5.0};
    BRepAlgoAPI_Cut cut{detail::ShapeAccess::occt(ring), drill.Shape()};
    const Shape drilled = detail::ShapeAccess::wrap(cut.Shape());
    for (const Shape& shape : {ring, spline, drilled}) {
        const core::Mesh mesh = mesh_of(shape, kRough);
        constexpr double kRing = std::numbers::pi * ((10.0 * 10.0) - (8.0 * 8.0)) * 4.0;
        EXPECT_NEAR(core::volume(mesh), kRing, kRing * 2e-2);
        // Each corner of the section turns by ninety degrees.
        EXPECT_LT(badly_lit(mesh, 30.0), 1e-3);
    }
}

// A face may run across the end of its surface's period, and the fold there
// is as inside it as any other.
TEST(RenderMesh, AFoldAtThePeriodsEndInsideAFaceIsKept) {
    const std::array corners{gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{4.0, 0.0, 0.0}, gp_Pnt{0.0, 3.0, 0.0},
                             gp_Pnt{0.0, 0.0, 0.0}};
    const auto outline = polyline_spline(corners);
    outline->SetPeriodic();
    const auto wall = detail::make_handle_as<Geom_Surface, Geom_SurfaceOfLinearExtrusion>(
        outline, gp_Dir{0.0, 0.0, 1.0});
    for (const double from : {2.5, -0.5}) {
        BRepBuilderAPI_MakeFace face{wall, from, from + 1.0, 0.0, 3.0, Precision::Confusion()};
        ASSERT_TRUE(face.IsDone());
        expect_lit_flat(mesh_of(detail::ShapeAccess::wrap(face.Face()), kCoarse));
    }
    // Of any period a file's face may be in, the kernel's own being put back.
    const auto folds = [&wall](double first, double last) {
        return detail::folds_of(wall,
                                {.u_first = first, .u_last = last, .v_first = 0.0, .v_last = 3.0},
                                detail::Across::U);
    };
    EXPECT_EQ(folds(5.5, 6.5), std::vector{6.0});
    EXPECT_EQ(folds(-7.5, -5.5), (std::vector{-7.0, -6.0}));
    EXPECT_EQ(folds(0.0, 3.0), (std::vector{1.0, 2.0}));
    EXPECT_TRUE(detail::folds_of(wall,
                                 {.u_first = 0.0, .u_last = 3.0, .v_first = 0.0, .v_last = 3.0},
                                 detail::Across::V)
                    .empty());
}

/// A prism 3 mm high over the closed outline `corners`, drawn as one curve: of
/// its three faces, one goes round all the sides.
TopoDS_Shape folded_prism(std::span<const gp_Pnt> corners) {
    const TopoDS_Edge edge = BRepBuilderAPI_MakeEdge{polyline_spline(corners)}.Edge();
    const TopoDS_Face base =
        BRepBuilderAPI_MakeFace{BRepBuilderAPI_MakeWire{edge}.Wire(), true}.Face();
    BRepPrimAPI_MakePrism prism{base, gp_Vec{0.0, 0.0, 3.0}};
    return prism.Shape();
}

/// The prism over the L (0, 0), (4, 0), (4, 1), (1, 1), (1, 4), (0, 4).
TopoDS_Shape folded_l() {
    return folded_prism(std::array{
        gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{4.0, 0.0, 0.0}, gp_Pnt{4.0, 1.0, 0.0}, gp_Pnt{1.0, 1.0, 0.0},
        gp_Pnt{1.0, 4.0, 0.0}, gp_Pnt{0.0, 4.0, 0.0}, gp_Pnt{0.0, 0.0, 0.0}});
}

// On the border of a face the kernel's nodes may be a millimetre from the
// fold, and the next face has the same ones: a side there is left whole, and
// the mesh closes, with no triangle lost.
TEST(RenderMesh, AFoldAwayFromTheNodesOfABorderLeavesNoHole) {
    const std::array corners{gp_Pnt{5.58627, 0.229849, 0.0},  gp_Pnt{4.68162, 3.49549, 0.0},
                             gp_Pnt{0.96061, 3.93739, 0.0},   gp_Pnt{-1.80884, 3.41841, 0.0},
                             gp_Pnt{-4.00416, 1.78744, 0.0},  gp_Pnt{-2.60678, -0.45223, 0.0},
                             gp_Pnt{-2.19543, -1.75186, 0.0}, gp_Pnt{-0.536642, -2.29838, 0.0},
                             gp_Pnt{2.2954, -3.16309, 0.0},   gp_Pnt{3.05832, -1.87123, 0.0},
                             gp_Pnt{5.58627, 0.229849, 0.0}};
    const core::Mesh mesh = mesh_of(detail::ShapeAccess::wrap(folded_prism(corners)), kCoarse);
    EXPECT_EQ(core::mesh_closure(core::weld(mesh, 1e-9)).boundary_edges, 0U);
    EXPECT_LT(badly_lit(mesh, 5.0), 1e-3);
}

// A node that is all but on the fold is taken for on it: parted beside it,
// a side would leave triangles too thin for the welded mesh to tell apart.
TEST(RenderMesh, AFoldBesideANodeLeavesNoSliver) {
    const std::array corners{gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{2.0, 0.0, 0.0}, gp_Pnt{2.0, 2.0, 0.0}};
    // The fold is at 1, and the middle node at 1 or a little past it.
    for (const auto& [middle, expected] : {std::pair{1.0, 4}, std::pair{1.0005, 4},  //
                                           std::pair{1.2, 8}}) {
        SCOPED_TRACE(middle);
        const Shape wall = extruded(polyline_spline(corners), gp_Dir{0.0, 0.0, 1.0}).at(0);
        const TopoDS_Face face =
            TopoDS::Face(TopExp_Explorer{detail::ShapeAccess::occt(wall), TopAbs_FACE}.Current());
        const auto fan = detail::make_handle<Poly_Triangulation>(5, 4, true);
        const std::array nodes{gp_Pnt2d{0.0, 0.0}, gp_Pnt2d{2.0, 0.0}, gp_Pnt2d{2.0, 3.0},
                               gp_Pnt2d{0.0, 3.0}, gp_Pnt2d{middle, 1.5}};
        for (int node = 1; node <= 5; ++node) {
            const gp_Pnt2d& at = nodes.at(static_cast<std::size_t>(node - 1));
            fan->SetUVNode(node, at);
            fan->SetNode(node, BRep_Tool::Surface(face)->Value(at.X(), at.Y()));
        }
        for (int side = 1; side <= 4; ++side) {
            fan->SetTriangle(side, Poly_Triangle{side, (side % 4) + 1, 5});
        }
        const BRep_Builder builder;
        builder.UpdateFace(face, fan);
        detail::part_at_creases(detail::ShapeAccess::occt(wall), kRenderTriangleCap,
                                Interrupt::never());
        TopLoc_Location location;
        EXPECT_EQ(BRep_Tool::Triangulation(face, location)->NbTriangles(), expected);
    }
}

// A corner where two folds cross is on both, and is lit from the side its
// triangle is on of each, also where the kernel has no node there: with its
// knots this close together it has none.
TEST(RenderMesh, ACornerWhereFoldsCrossIsLitFromItsOwnFlat) {
    constexpr std::array kAlong{0.0, 1.861, 5.347, 10.272, 12.691, 13.7};
    constexpr std::array kAcross{0.0, 1.079, 5.93, 9.047, 13.587, 18.393};
    constexpr double kKnots = 1e-5;
    NCollection_Array2<gp_Pnt> poles(1, 6, 1, 6);
    NCollection_Array1<double> along(1, 6);
    NCollection_Array1<double> across(1, 6);
    NCollection_Array1<int> times(1, 6);
    for (int row = 1; row <= 6; ++row) {
        const double x = kAlong.at(static_cast<std::size_t>(row - 1));
        along(row) = x * kKnots;
        across(row) = kAcross.at(static_cast<std::size_t>(row - 1)) * kKnots;
        times(row) = row == 1 || row == 6 ? 2 : 1;
        for (int column = 1; column <= 6; ++column) {
            // Up and down both ways: each cell is flat.
            const double y = kAcross.at(static_cast<std::size_t>(column - 1));
            poles(row, column) = gp_Pnt{x, y, (row % 2) + (column % 2) * 1.0};
        }
    }
    const auto waves = detail::make_handle_as<Geom_Surface, Geom_BSplineSurface>(
        poles, along, across, times, times, 1, 1);
    // What is left is next to the border, where a triangle crosses a fold.
    const core::Mesh mesh = mesh_of(
        face_on(waves), {.deflection = Millimetres{0.5}, .angular_deflection = Degrees{30.0}});
    EXPECT_LT(badly_lit(mesh, 1.0), 0.01);
}

// Where folds cross, the second is found at the surface's own parameters
// and not at those the first gave its nodes to be lit by: no triangle lies over
// another, which neither the volume nor the closure would show.
TEST(RenderMesh, FoldsThatCrossOffTheMiddleCoverTheFaceOnce) {
    // Flat but for the one pole where they cross, 1 mm up: four slopes.
    constexpr std::array kAt{0.0, 6.5, 10.0};
    NCollection_Array2<gp_Pnt> poles(1, 3, 1, 3);
    NCollection_Array1<double> knots(1, 3);
    NCollection_Array1<int> times(1, 3);
    for (int row = 1; row <= 3; ++row) {
        const double x = kAt.at(static_cast<std::size_t>(row - 1));
        knots(row) = x;
        times(row) = row == 2 ? 1 : 2;
        for (int column = 1; column <= 3; ++column) {
            const double y = kAt.at(static_cast<std::size_t>(column - 1));
            poles(row, column) = gp_Pnt{x, y, row == 2 && column == 3 ? 1.0 : 0.0};
        }
    }
    const auto slopes = detail::make_handle_as<Geom_Surface, Geom_BSplineSurface>(
        poles, knots, knots, times, times, 1, 1);
    BRepPrimAPI_MakePrism slab{detail::ShapeAccess::occt(face_on(slopes)), gp_Vec{0.0, 0.0, -4.0}};
    BRepPrimAPI_MakeCylinder drill{gp_Ax2{gp_Pnt{6.0, 2.0, -9.0}, gp_Dir{0.0, 0.0, 1.0}}, 1.5,
                                   20.0};
    BRepAlgoAPI_Cut bored{slab.Shape(), drill.Shape()};
    const core::Mesh mesh = mesh_of(detail::ShapeAccess::wrap(bored.Shape()), kCoarse);
    // Measured on the solid cut finely: 384.89 mm².
    EXPECT_NEAR(area_of(mesh), 384.89, 0.4);
    EXPECT_LT(badly_lit(mesh, 30.0), 1e-5);
}

// Parting a fold adds triangles, and a shape that fitted under the cap before
// still does.
TEST(RenderMesh, AFoldIsNotPartedPastTheCap) {
    const Shape shape = detail::ShapeAccess::wrap(folded_l());
    const core::Mesh whole = mesh_of(shape, kCoarse);
    const std::size_t parted = whole.triangles.size();
    const auto capped = detail::render_mesh(shape, kCoarse, Interrupt::never(), parted - 1, {});
    ASSERT_TRUE(capped.has_value()) << capped.error().message.text();
    EXPECT_LT(capped->triangles.size(), parted);
    EXPECT_GT(badly_lit(*capped, 0.1), 1e-3);

    // A solid that is twice in an object has one mesh, drawn twice.
    TopoDS_Compound twice;
    const BRep_Builder builder;
    builder.MakeCompound(twice);
    builder.Add(twice, detail::ShapeAccess::occt(shape));
    builder.Add(twice, detail::ShapeAccess::occt(shape));
    for (const std::size_t cap : {(2 * parted) - 1, 2 * parted}) {
        const auto both = detail::render_mesh(detail::ShapeAccess::wrap(twice), kCoarse,
                                              Interrupt::never(), cap, {});
        ASSERT_TRUE(both.has_value()) << both.error().message.text();
        EXPECT_EQ(both->triangles.size() == 2 * parted, cap == 2 * parted);
    }
}

// A folded face is lit by its flats, and the mesh is the solid's whatever
// stands by: alone, fused to a plate flush with
// its end, and with a box in its notch in one object. Cut at its folds by the
// kernel, the plate's lost a part of two faces, and the box was drawn thrice.
TEST(RenderMesh, AFoldedFaceLeavesTheSolidWhole) {
    const TopoDS_Shape folded = folded_l();
    ASSERT_EQ(face_count(detail::ShapeAccess::wrap(folded)), 3U);
    constexpr double kPrism = 21.0;

    BRepPrimAPI_MakeBox plate{gp_Pnt{-5.0, -1.0, -1.0}, 9.0, 9.0, 1.0};
    BRepAlgoAPI_Fuse fused{folded, plate.Shape()};
    TopoDS_Compound beside;
    const BRep_Builder builder;
    builder.MakeCompound(beside);
    builder.Add(beside, folded);
    BRepPrimAPI_MakeBox box{gp_Pnt{1.0, 1.0, 0.0}, 2.0, 2.0, 3.0};
    builder.Add(beside, box.Shape());
    struct Case {
        TopoDS_Shape shape;
        double volume;
    };
    for (const auto& [shape, held] :
         {Case{folded, kPrism}, Case{fused.Shape(), kPrism + 81.0}, Case{beside, kPrism + 12.0}}) {
        SCOPED_TRACE(held);
        const core::Mesh mesh = mesh_of(detail::ShapeAccess::wrap(shape), kCoarse);
        EXPECT_NEAR(core::volume(mesh), held, held * 1e-3);
        expect_lit_flat(mesh);
    }
    // It closes as it did: no face has a corner on its border that the next lacks.
    const core::Mesh alone = mesh_of(detail::ShapeAccess::wrap(folded), kCoarse);
    EXPECT_EQ(core::mesh_closure(core::weld(alone, 1e-9)).boundary_edges, 0U);
}

// A curve has no faces, and so no triangles: no error, as `tessellate`.
TEST(RenderMesh, ACurveGivesAnEmptyMesh) {
    const core::Mesh mesh = mesh_of(made(make_line(kOrigin, {.x = 1.0, .y = 0.0, .z = 0.0})));
    EXPECT_TRUE(mesh.positions.empty());
    EXPECT_TRUE(mesh.normals.empty());
    EXPECT_TRUE(mesh.triangles.empty());
}

TEST(RenderMesh, RefusesOptionsOutOfRange) {
    const Shape box = made(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}));
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    const auto expect_refused = [&box](const RenderMeshOptions& options) {
        const auto mesh = render_mesh(box, options, Interrupt::never());
        ASSERT_FALSE(mesh.has_value());
        EXPECT_EQ(mesh.error().kind, GeometryErrorKind::InvalidArgument);
    };
    for (const double deflection : {0.0, -1.0, 0.0005, kNaN}) {
        SCOPED_TRACE(deflection);
        expect_refused({.deflection = Millimetres{deflection}});
    }
    for (const double angle : {0.0, -5.0, 0.5, 91.0, kNaN}) {
        SCOPED_TRACE(angle);
        expect_refused({.angular_deflection = Degrees{angle}});
    }
}

// A box is 12 triangles: a cap of 12 takes it, and one of 11 does not.
TEST(RenderMesh, RefusesMoreTrianglesThanTheCap) {
    const Shape box = made(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}));
    const auto within = detail::render_mesh(box, {}, Interrupt::never(), 12, {});
    ASSERT_TRUE(within.has_value()) << within.error().message.text();
    EXPECT_EQ(within->triangles.size(), 12U);
    const auto over = detail::render_mesh(box, {}, Interrupt::never(), 11, {});
    ASSERT_FALSE(over.has_value());
    EXPECT_EQ(over.error().kind, GeometryErrorKind::InvalidArgument);
    EXPECT_NE(over.error().message.text().find("coarser"), std::string::npos)
        << over.error().message.text();
}

// A stop requested at any of the places it looks for one ends it there: a
// box is one copy, one kernel run and six faces.
TEST(RenderMesh, StopsWhereverItLooks) {
    const Shape box = made(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}));
    std::vector<RenderMeshCheck> checks;
    const auto whole =
        detail::render_mesh(box, {}, Interrupt::never(), kRenderTriangleCap,
                            [&checks](RenderMeshCheck check) { checks.push_back(check); });
    ASSERT_TRUE(whole.has_value()) << whole.error().message.text();
    using enum RenderMeshCheck;
    ASSERT_EQ(checks, (std::vector{Copy, Mesh, Face, Face, Face, Face, Face, Face}));
    for (std::size_t at = 0; at < checks.size(); ++at) {
        SCOPED_TRACE(at);
        std::stop_source source;
        const Interrupt interrupt{source.get_token()};
        std::size_t seen = 0;
        const auto stopped = detail::render_mesh(box, {}, interrupt, kRenderTriangleCap,
                                                 [&seen, &source, at](RenderMeshCheck) {
                                                     if (seen++ == at) {
                                                         source.request_stop();
                                                     }
                                                 });
        ASSERT_FALSE(stopped.has_value());
        EXPECT_EQ(stopped.error().kind, GeometryErrorKind::Cancelled)
            << stopped.error().message.text();
        EXPECT_EQ(seen, at + 1);
    }
}

// Progress goes into the stage the caller set, and to its end.
TEST(RenderMesh, ReportsIntoItsCallersStage) {
    const std::stop_source source;
    const Interrupt interrupt{source.get_token()};
    interrupt.stage(0, 2);
    const Shape box = made(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}));
    ASSERT_TRUE(render_mesh(box, {}, interrupt).has_value());
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 0.5);
}

}  // namespace
}  // namespace lilivy::geometry
