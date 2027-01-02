// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/display.hpp"

#include <BRepAlgoAPI_BuilderAlgo.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <NCollection_IndexedMap.hxx>
#include <NCollection_List.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <stop_token>
#include <utility>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/render_mesh.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/surface.hpp"
#include "lilivy/geometry/tessellate.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;

constexpr Millimetres kDeflection{0.1};
// The box: (0, 0, 0) to (10, 20, 5).
constexpr Point3 kBoxMax{10.0, 20.0, 5.0};
// A box's edges are straight, so the mesh puts their ends on the corners up
// to rounding.
constexpr double kOnCorner = 1e-9;

Shape make_test_box() {
    auto box = make_box(Millimetres{kBoxMax.x}, Millimetres{kBoxMax.y}, Millimetres{kBoxMax.z});
    return std::move(box).value();
}

Display display_of(const Shape& shape) {
    auto drawn = display(shape, kDeflection);
    EXPECT_TRUE(drawn.has_value()) << drawn.error().message.text();
    return drawn.has_value() ? *std::move(drawn) : Display{};
}

bool near(const Point3& actual, const gp_Pnt& expected) {
    return std::abs(actual.x - expected.X()) < kOnCorner &&
           std::abs(actual.y - expected.Y()) < kOnCorner &&
           std::abs(actual.z - expected.Z()) < kOnCorner;
}

bool is_corner(const Point3& point) {
    const auto on = [](double value, double max) {
        return std::abs(value) < kOnCorner || std::abs(value - max) < kOnCorner;
    };
    return on(point.x, kBoxMax.x) && on(point.y, kBoxMax.y) && on(point.z, kBoxMax.z);
}

// Twelve edges, each drawn, each from one corner to another.
TEST(Display, BoxHasTwelveEdgesBetweenCorners) {
    const Display drawn = display_of(make_test_box());
    ASSERT_EQ(drawn.edges.edges.size(), 12U);
    for (const core::Polyline& edge : drawn.edges.edges) {
        ASSERT_GE(edge.points.size(), 2U);
        EXPECT_TRUE(is_corner(edge.points.front()));
        EXPECT_TRUE(is_corner(edge.points.back()));
    }
    const auto box = core::bounds(drawn.edges);
    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(box->max.x, kBoxMax.x, kOnCorner);
    EXPECT_NEAR(box->max.y, kBoxMax.y, kOnCorner);
    EXPECT_NEAR(box->max.z, kBoxMax.z, kOnCorner);
}

// An edge's index is its index in the kernel's edge map: the polyline at
// index i runs between the two vertices of the map's edge i + 1. A box's
// edges all have the same shape of polyline, so only their ends tell one
// numbering from another.
TEST(Display, EdgeIndexIsTheKernelsEdgeMapIndex) {
    const Shape box = make_test_box();
    const Display drawn = display_of(box);
    NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> map;
    TopExp::MapShapes(detail::ShapeAccess::occt(box), TopAbs_EDGE, map);
    ASSERT_EQ(drawn.edges.edges.size(), static_cast<std::size_t>(map.Extent()));
    for (int index = 1; index <= map.Extent(); ++index) {
        TopoDS_Vertex first;
        TopoDS_Vertex last;
        TopExp::Vertices(TopoDS::Edge(map.FindKey(index)), first, last);
        const gp_Pnt from = BRep_Tool::Pnt(first);
        const gp_Pnt to = BRep_Tool::Pnt(last);
        const core::Polyline& edge = drawn.edges.edges.at(static_cast<std::size_t>(index - 1));
        ASSERT_GE(edge.points.size(), 2U);
        const Point3& start = edge.points.front();
        const Point3& end = edge.points.back();
        EXPECT_TRUE((near(start, from) && near(end, to)) || (near(start, to) && near(end, from)))
            << "edge " << index;
    }
}

// The faces are tessellate's, position for position.
TEST(Display, MeshIsTessellates) {
    const core::Mesh drawn = display_of(make_test_box()).mesh;
    auto tessellated = tessellate(make_test_box(), kDeflection);
    ASSERT_TRUE(tessellated.has_value());
    const core::Mesh& mesh = *tessellated;
    ASSERT_FALSE(mesh.triangles.empty());
    ASSERT_EQ(drawn.positions.size(), mesh.positions.size());
    for (std::size_t index = 0; index < mesh.positions.size(); ++index) {
        EXPECT_EQ(drawn.positions.at(index).x, mesh.positions.at(index).x);
        EXPECT_EQ(drawn.positions.at(index).y, mesh.positions.at(index).y);
        EXPECT_EQ(drawn.positions.at(index).z, mesh.positions.at(index).z);
    }
    ASSERT_EQ(drawn.normals.size(), mesh.normals.size());
    for (std::size_t index = 0; index < mesh.normals.size(); ++index) {
        EXPECT_EQ(drawn.normals.at(index).x, mesh.normals.at(index).x);
        EXPECT_EQ(drawn.normals.at(index).y, mesh.normals.at(index).y);
        EXPECT_EQ(drawn.normals.at(index).z, mesh.normals.at(index).z);
    }
    EXPECT_EQ(drawn.triangles, mesh.triangles);
}

// The polylines of `shape`'s edges, each beside the kernel edge of the same
// index, for the tests below that need to know which edge is which.
struct EdgeAt {
    TopoDS_Edge edge;
    const core::Polyline* line;
};

std::vector<EdgeAt> edges_of(const Shape& shape, const Display& drawn) {
    NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> map;
    TopExp::MapShapes(detail::ShapeAccess::occt(shape), TopAbs_EDGE, map);
    EXPECT_EQ(drawn.edges.edges.size(), static_cast<std::size_t>(map.Extent()));
    std::vector<EdgeAt> result;
    for (int index = 1;
         index <= map.Extent() && static_cast<std::size_t>(index) <= drawn.edges.edges.size();
         ++index) {
        result.push_back(
            EdgeAt{.edge = TopoDS::Edge(map.FindKey(index)),
                   .line = &drawn.edges.edges.at(static_cast<std::size_t>(index - 1))});
    }
    return result;
}

// Whether `edge` closes one of the faces of `shape` onto itself.
bool is_seam_of(const TopoDS_Shape& shape, const TopoDS_Edge& edge) {
    for (TopExp_Explorer faces{shape, TopAbs_FACE}; faces.More(); faces.Next()) {
        const TopoDS_Face& face = TopoDS::Face(faces.Current());
        for (TopExp_Explorer edges{face, TopAbs_EDGE}; edges.More(); edges.Next()) {
            if (edges.Current().IsSame(edge) && BRep_Tool::IsClosed(edge, face)) {
                return true;
            }
        }
    }
    return false;
}

// A cylinder's side is closed by a seam, which keeps its index with nothing
// to draw; its two rims are drawn, and lie on the cylinder.
TEST(Display, SeamIsKeptButNotDrawn) {
    constexpr double kRadius = 3.0;
    constexpr double kHeight = 4.0;
    const Shape cylinder =
        detail::ShapeAccess::wrap(BRepPrimAPI_MakeCylinder{kRadius, kHeight}.Shape());
    const Display drawn = display_of(cylinder);
    int seams = 0;
    for (const EdgeAt& at : edges_of(cylinder, drawn)) {
        if (is_seam_of(detail::ShapeAccess::occt(cylinder), at.edge)) {
            ++seams;
            EXPECT_TRUE(at.line->points.empty());
            continue;
        }
        ASSERT_GE(at.line->points.size(), 3U);  // A circle, not a chord.
        for (const Point3& point : at.line->points) {
            EXPECT_NEAR(std::hypot(point.x, point.y), kRadius, kDeflection.value());
        }
    }
    EXPECT_EQ(seams, 1);
}

// A cone's apex is a degenerated edge: a point the kernel stores as an
// edge. It keeps its index with nothing to draw.
TEST(Display, DegeneratedEdgeIsKeptButNotDrawn) {
    const Shape cone = detail::ShapeAccess::wrap(BRepPrimAPI_MakeCone{3.0, 0.0, 4.0}.Shape());
    const Display drawn = display_of(cone);
    int degenerated = 0;
    for (const EdgeAt& at : edges_of(cone, drawn)) {
        if (BRep_Tool::Degenerated(at.edge)) {
            ++degenerated;
            EXPECT_TRUE(at.line->points.empty());
        }
    }
    EXPECT_EQ(degenerated, 1);
}

// An edge on no face, here a lone circle, has no triangles to follow and is
// sampled from its curve: every point on the circle, closed, and more than
// a few of them at this deflection.
TEST(Display, FreeEdgeIsSampledFromItsCurve) {
    constexpr double kRadius = 5.0;
    const gp_Circ circle{gp_Ax2{gp_Pnt{1.0, 2.0, 3.0}, gp_Dir{0.0, 0.0, 1.0}}, kRadius};
    const Shape wire = detail::ShapeAccess::wrap(BRepBuilderAPI_MakeEdge{circle}.Shape());
    const Display drawn = display_of(wire);
    EXPECT_TRUE(drawn.mesh.triangles.empty());
    ASSERT_EQ(drawn.edges.edges.size(), 1U);
    const core::Polyline& line = drawn.edges.edges.front();
    ASSERT_GT(line.points.size(), 8U);
    for (const Point3& point : line.points) {
        EXPECT_NEAR(std::hypot(point.x - 1.0, point.y - 2.0), kRadius, 1e-9);
        EXPECT_NEAR(point.z, 3.0, 1e-9);
    }
    EXPECT_NEAR(line.points.front().x, line.points.back().x, 1e-9);
    EXPECT_NEAR(line.points.front().y, line.points.back().y, 1e-9);
    // No chord strays further from the circle than the deflection.
    for (std::size_t index = 1; index < line.points.size(); ++index) {
        const Point3& a = line.points.at(index - 1);
        const Point3& b = line.points.at(index);
        const double mid_x = ((a.x + b.x) / 2.0) - 1.0;
        const double mid_y = ((a.y + b.y) / 2.0) - 2.0;
        EXPECT_LE(kRadius - std::hypot(mid_x, mid_y), kDeflection.value() + 1e-9);
    }
}

// Where the face inside the box below lies: the plane x = 5, from y 5 to
// 15 and z 1 to 4, clear of the box's own faces.
constexpr double kInsideX = 5.0;

bool on_inside_plane(const Point3& point) { return std::abs(point.x - kInsideX) < kOnCorner; }

// The test box with a face inside it, kept in the solid as an internal
// face: what the kernel's general fuse makes of a solid and a face that
// lies within it, as a boolean can.
Shape box_with_internal_face() {
    BRepBuilderAPI_MakePolygon outline{gp_Pnt{kInsideX, 5.0, 1.0}, gp_Pnt{kInsideX, 15.0, 1.0},
                                       gp_Pnt{kInsideX, 15.0, 4.0}, gp_Pnt{kInsideX, 5.0, 4.0},
                                       true};
    const TopoDS_Face face = BRepBuilderAPI_MakeFace{outline.Wire(), true}.Face();
    NCollection_List<TopoDS_Shape> arguments;
    arguments.Append(detail::ShapeAccess::occt(make_test_box()));
    arguments.Append(face);
    BRepAlgoAPI_BuilderAlgo fuse;
    fuse.SetArguments(arguments);
    fuse.SetRunParallel(false);
    fuse.Build();
    EXPECT_FALSE(fuse.HasErrors());
    // The result is a compound; the solid, with the face inside, is in it.
    const TopExp_Explorer solid{fuse.Shape(), TopAbs_SOLID};
    EXPECT_TRUE(solid.More());
    return detail::ShapeAccess::wrap(solid.More() ? solid.Current() : fuse.Shape());
}

// A face oriented INTERNAL bounds no outside, so it has no outward side to
// wind toward: it is left out of the mesh, and the box draws as the plain
// box. Its edges are still drawn (#4).
TEST(Display, InternalFaceIsNotMeshedButItsEdgesAreDrawn) {
    const Shape shape = box_with_internal_face();
    int internal = 0;
    for (TopExp_Explorer faces{detail::ShapeAccess::occt(shape), TopAbs_FACE}; faces.More();
         faces.Next()) {
        internal += faces.Current().Orientation() == TopAbs_INTERNAL ? 1 : 0;
    }
    ASSERT_EQ(internal, 1) << "the test shape has no internal face";

    const Display drawn = display_of(shape);
    auto tessellated = tessellate(shape, kDeflection);
    ASSERT_TRUE(tessellated.has_value()) << tessellated.error().message.text();
    for (const core::Mesh* mesh : std::array<const core::Mesh*, 2>{&drawn.mesh, &*tessellated}) {
        ASSERT_FALSE(mesh->triangles.empty());
        for (const auto& [first, second, third] : mesh->triangles) {
            EXPECT_FALSE(on_inside_plane(mesh->positions.at(first)) &&
                         on_inside_plane(mesh->positions.at(second)) &&
                         on_inside_plane(mesh->positions.at(third)))
                << "a triangle lies on the internal face";
        }
    }

    int inside_edges = 0;
    for (const core::Polyline& edge : drawn.edges.edges) {
        if (!edge.points.empty() && std::ranges::all_of(edge.points, on_inside_plane)) {
            ++inside_edges;
        }
    }
    EXPECT_EQ(inside_edges, 4);
}

/// A flat square of 4 mm in the plane x = `x`.
TopoDS_Face square_at(double x) {
    BRepBuilderAPI_MakePolygon outline{gp_Pnt{x, 0.0, 0.0}, gp_Pnt{x, 4.0, 0.0},
                                       gp_Pnt{x, 4.0, 4.0}, gp_Pnt{x, 0.0, 4.0}, true};
    return BRepBuilderAPI_MakeFace{outline.Wire(), true}.Face();
}

/// The area of the triangles of `mesh` whose corners all lie at x = `x`.
double area_at(const core::Mesh& mesh, double x) {
    double area = 0.0;
    for (const auto& [first, second, third] : mesh.triangles) {
        const auto corner = [&mesh](std::uint32_t index) {
            const Point3& at = mesh.positions.at(index);
            return gp_Pnt{at.x, at.y, at.z};
        };
        const gp_Pnt start = corner(first);
        if (std::abs(start.X() - x) < kOnCorner && std::abs(corner(second).X() - x) < kOnCorner &&
            std::abs(corner(third).X() - x) < kOnCorner) {
            area +=
                gp_Vec{start, corner(second)}.Crossed(gp_Vec{start, corner(third)}).Magnitude() /
                2.0;
        }
    }
    return area;
}

// With no solid round it, a face oriented internal or external is a surface
// like any other, and one on a solid's outside is a sheet there: all are
// drawn, and a click meets them (#36).
TEST(Display, AFaceThatBoundsNoSolidIsMeshed) {
    constexpr double kAt = -3.0;
    constexpr double kArea = 16.0;
    const BRep_Builder builder;
    for (const TopAbs_Orientation orientation :
         {TopAbs_FORWARD, TopAbs_REVERSED, TopAbs_INTERNAL, TopAbs_EXTERNAL}) {
        SCOPED_TRACE(static_cast<int>(orientation));
        TopoDS_Shell shell;
        builder.MakeShell(shell);
        builder.Add(shell, square_at(kAt).Oriented(orientation));
        TopoDS_Compound loose;
        builder.MakeCompound(loose);
        builder.Add(loose, square_at(kAt).Oriented(orientation));
        for (const TopoDS_Shape& whole : {TopoDS_Shape{shell}, TopoDS_Shape{loose}}) {
            const Shape shape = detail::ShapeAccess::wrap(whole);
            EXPECT_NEAR(area_at(display_of(shape).mesh, kAt), kArea, 1e-9);
            const auto rendered = render_mesh(shape, RenderMeshOptions{}, Interrupt::never());
            ASSERT_TRUE(rendered.has_value()) << rendered.error().message.text();
            EXPECT_NEAR(area_at(*rendered, kAt), kArea, 1e-9);
        }
    }
}

TEST(Display, AFaceOnASolidsOutsideIsMeshed) {
    constexpr double kAt = -3.0;
    const BRep_Builder builder;
    TopoDS_Shell sheet;
    builder.MakeShell(sheet);
    builder.Add(sheet, square_at(kAt));
    TopoDS_Shape solid =
        TopExp_Explorer{detail::ShapeAccess::occt(make_test_box()), TopAbs_SOLID}.Current();
    builder.Add(solid, sheet.Oriented(TopAbs_EXTERNAL));
    const Shape shape = detail::ShapeAccess::wrap(solid);
    EXPECT_NEAR(area_at(display_of(shape).mesh, kAt), 16.0, 1e-9);
    // A click on it finds a sheet, turned to the eye, and not an outside.
    for (const double eye : {1.0, -1.0}) {
        const auto met = surface_frame(shape, Point3{.x = kAt, .y = 2.0, .z = 2.0},
                                       core::Vector3{.x = eye, .y = 0.0, .z = 0.0});
        ASSERT_TRUE(met.has_value()) << met.error().message.text();
        EXPECT_TRUE(met->sheet.has_value());
        EXPECT_NEAR(met->normal.x, eye, 1e-9);
    }
}

std::size_t count_of(const Display& drawn, core::SnapKind kind) {
    return static_cast<std::size_t>(
        std::ranges::count(drawn.snaps, kind, &core::SnapCandidate::kind));
}

double distance(const Point3& from, const Point3& to) {
    return std::hypot(to.x - from.x, to.y - from.y, to.z - from.z);
}

// A box offers its 8 corners as End and its 12 edges' middles as Mid, and
// nothing else.
TEST(DisplaySnaps, BoxHasEightEndsAndTwelveMids) {
    const Display drawn = display_of(make_test_box());
    EXPECT_EQ(count_of(drawn, core::SnapKind::End), 8U);
    EXPECT_EQ(count_of(drawn, core::SnapKind::Mid), 12U);
    EXPECT_EQ(drawn.snaps.size(), 20U);
    for (const core::SnapCandidate& snap : drawn.snaps) {
        if (snap.kind == core::SnapKind::End) {
            EXPECT_TRUE(is_corner(snap.point));
        }
    }
}

// A circle offers its centre, and four quadrant points at its radius, one
// of them along world X from the centre.
TEST(DisplaySnaps, CircleHasACentreAndFourQuadrants) {
    constexpr Point3 kCentre{1.0, 2.0, 3.0};
    constexpr double kRadius = 5.0;
    const auto circle = make_circle(kCentre, core::Vector3{0.0, 0.0, 1.0}, Millimetres{kRadius});
    ASSERT_TRUE(circle.has_value());
    const Display drawn = display_of(*circle);
    ASSERT_EQ(count_of(drawn, core::SnapKind::Centre), 1U);
    ASSERT_EQ(count_of(drawn, core::SnapKind::Quad), 4U);
    bool along_x = false;
    for (const core::SnapCandidate& snap : drawn.snaps) {
        if (snap.kind == core::SnapKind::Centre) {
            EXPECT_LT(distance(snap.point, kCentre), 1e-9);
        }
        if (snap.kind == core::SnapKind::Quad) {
            EXPECT_NEAR(distance(snap.point, kCentre), kRadius, 1e-9);
            along_x =
                along_x || distance(snap.point, {kCentre.x + kRadius, kCentre.y, kCentre.z}) < 1e-9;
        }
    }
    EXPECT_TRUE(along_x);
}

// A line's Mid is halfway along it, and its two ends are End.
TEST(DisplaySnaps, LineMidIsItsMiddle) {
    const auto line = make_line(Point3{0.0, 0.0, 0.0}, Point3{10.0, 4.0, 2.0});
    ASSERT_TRUE(line.has_value());
    const Display drawn = display_of(*line);
    EXPECT_EQ(count_of(drawn, core::SnapKind::End), 2U);
    ASSERT_EQ(count_of(drawn, core::SnapKind::Mid), 1U);
    const auto mid =
        std::ranges::find(drawn.snaps, core::SnapKind::Mid, &core::SnapCandidate::kind);
    EXPECT_LT(distance(mid->point, {5.0, 2.0, 1.0}), 1e-9);
}

// A half circle reaches three of its quadrant points, the two at its ends
// and the one between.
TEST(DisplaySnaps, ArcHasOnlyTheQuadrantsItReaches) {
    const auto arc = make_arc(Point3{5.0, 0.0, 0.0}, Point3{0.0, 5.0, 0.0}, Point3{-5.0, 0.0, 0.0});
    ASSERT_TRUE(arc.has_value());
    const Display drawn = display_of(*arc);
    EXPECT_EQ(count_of(drawn, core::SnapKind::Centre), 1U);
    EXPECT_EQ(count_of(drawn, core::SnapKind::Quad), 3U);
    for (const core::SnapCandidate& snap : drawn.snaps) {
        if (snap.kind == core::SnapKind::Quad) {
            EXPECT_GT(snap.point.y, -1e-9);
        }
    }
}

// A cylinder's seam offers no Mid: only its two circles do.
TEST(DisplaySnaps, SeamOffersNoMid) {
    const auto cylinder = make_cylinder(Point3{0.0, 0.0, 0.0}, core::Vector3{0.0, 0.0, 1.0},
                                        Millimetres{1.0}, Millimetres{2.0});
    ASSERT_TRUE(cylinder.has_value());
    const Display drawn = display_of(*cylinder);
    EXPECT_EQ(count_of(drawn, core::SnapKind::Mid), 2U);
    EXPECT_EQ(count_of(drawn, core::SnapKind::Centre), 2U);
    EXPECT_EQ(count_of(drawn, core::SnapKind::Quad), 8U);
}

TEST(Display, RejectsADeflectionThatIsNotPositive) {
    const Shape box = make_test_box();
    for (const double deflection : {0.0, -0.1, std::numeric_limits<double>::quiet_NaN(),
                                    std::numeric_limits<double>::infinity()}) {
        const auto drawn = display(box, Millimetres{deflection});
        ASSERT_FALSE(drawn.has_value()) << "deflection " << deflection;
        EXPECT_EQ(drawn.error().kind, GeometryErrorKind::InvalidArgument);
    }
}

// display meshes through the same check as tessellate (#5).
TEST(Display, RejectsADeflectionBelowTheFloor) {
    const Shape box = make_test_box();
    const auto at_floor = display(box, kDeflectionFloor);
    EXPECT_TRUE(at_floor.has_value()) << at_floor.error().message.text();
    const auto drawn = display(box, Millimetres{std::nextafter(kDeflectionFloor.value(), 0.0)});
    ASSERT_FALSE(drawn.has_value()) << "a deflection below the floor was taken";
    EXPECT_EQ(drawn.error().kind, GeometryErrorKind::InvalidArgument);
}

TEST(Display, StopsWhenAskedTo) {
    const auto ball = make_sphere({.x = 0.0, .y = 0.0, .z = 0.0}, Millimetres{5.0});
    ASSERT_TRUE(ball.has_value());
    std::stop_source source;
    source.request_stop();
    const auto drawn = display(*ball, kDeflection, Interrupt{source.get_token()});
    ASSERT_FALSE(drawn.has_value());
    EXPECT_EQ(drawn.error().kind, GeometryErrorKind::Cancelled) << drawn.error().message.text();
}

}  // namespace
}  // namespace lilivy::geometry
