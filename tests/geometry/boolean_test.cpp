// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/boolean.hpp"

#include <BRepAdaptor_Surface.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GeomAbs_SurfaceType.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <gp_Pnt.hxx>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <expected>
#include <functional>
#include <numbers>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

#include "lilivy/core/cutter.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/cutter.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/ring.hpp"
#include "lilivy/geometry/setting.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;
using core::Vector3;

constexpr double kPi = std::numbers::pi;
// Volumes agree with their formulas to this, relative to the volume.
constexpr double kRelative = 1e-6;

/// The box from `low` to `high`, which the layer has no factory for: its
/// boxes start at the origin.
Shape box(const gp_Pnt& low, const gp_Pnt& high) {
    return detail::ShapeAccess::wrap(BRepPrimAPI_MakeBox{low, high}.Shape());
}

/// `shape`, which the test expects to have been made.
Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.value_or(box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{1.0, 1.0, 1.0}));
}

void expect_volume(const Shape& shape, double expected) {
    const auto enclosed = volume(shape);
    ASSERT_TRUE(enclosed.has_value()) << enclosed.error().message.text();
    EXPECT_NEAR(*enclosed, expected, expected * kRelative);
}

void expect_rejected(const std::expected<Shape, GeometryError>& result) {
    ASSERT_FALSE(result.has_value()) << "a shape was made";
    EXPECT_EQ(result.error().kind, GeometryErrorKind::InvalidArgument)
        << result.error().message.text();
}

/// How many of `type` `shape` holds, each counted once per occurrence.
int count(const Shape& shape, TopAbs_ShapeEnum type) {
    int found = 0;
    for (TopExp_Explorer explorer{detail::ShapeAccess::occt(shape), type}; explorer.More();
         explorer.Next()) {
        ++found;
    }
    return found;
}

// Two 10 mm cubes that overlap in a 5 mm cube: 1000 + 1000 - 125.
TEST(Boolean, UnionOfOverlappingBoxes) {
    const std::array solids{box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0}),
                            box(gp_Pnt{5.0, 5.0, 5.0}, gp_Pnt{15.0, 15.0, 15.0})};
    const Shape united = made(boolean_union(solids));
    expect_volume(united, 1875.0);
    EXPECT_EQ(count(united, TopAbs_SOLID), 1);
}

// A cylinder of radius 2 right through a 10 mm cube takes 40π out of it.
TEST(Boolean, BoxMinusACylinderThroughIt) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    const std::array tools{made(make_cylinder(Point3{5.0, 5.0, -1.0}, Vector3{0.0, 0.0, 1.0},
                                              Millimetres{2.0}, Millimetres{12.0}))};
    expect_volume(made(boolean_difference(cube, tools)), 1000.0 - (40.0 * kPi));
}

// Two spheres of radius r whose centres are d apart share a lens of volume
// π (4r + d) (2r - d)² / 12.
TEST(Boolean, IntersectionOfTwoSpheresIsALens) {
    constexpr double kRadius = 5.0;
    constexpr double kApart = 6.0;
    const Shape first = made(make_sphere(Point3{0.0, 0.0, 0.0}, Millimetres{kRadius}));
    const Shape second = made(make_sphere(Point3{kApart, 0.0, 0.0}, Millimetres{kRadius}));
    const double lens =
        kPi * ((4.0 * kRadius) + kApart) * std::pow((2.0 * kRadius) - kApart, 2) / 12.0;
    expect_volume(made(boolean_intersection(first, second)), lens);
}

// Tools that miss the target take nothing from it.
TEST(Boolean, DifferenceWithDisjointToolsLeavesTheTarget) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    const std::array tools{box(gp_Pnt{20.0, 0.0, 0.0}, gp_Pnt{25.0, 5.0, 5.0}),
                           made(make_sphere(Point3{0.0, 0.0, 30.0}, Millimetres{3.0}))};
    const Shape left = made(boolean_difference(cube, tools));
    expect_volume(left, 1000.0);
    EXPECT_EQ(count(left, TopAbs_FACE), 6);
}

// Two boxes side by side, a gap of half the modeling tolerance between
// them, are one box: the gap counts as touching, and the faces that line
// up merge, so the result has a box's six faces.
TEST(Boolean, BoxesSideBySideUniteIntoOneBoxOfSixFaces) {
    const double gap = kModelingTolerance.value() / 2.0;
    const std::array solids{box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0}),
                            box(gp_Pnt{10.0 + gap, 0.0, 0.0}, gp_Pnt{20.0, 10.0, 10.0})};
    const Shape united = made(boolean_union(solids));
    EXPECT_EQ(count(united, TopAbs_SOLID), 1);
    EXPECT_EQ(count(united, TopAbs_FACE), 6);
    const auto enclosed = volume(united);
    ASSERT_TRUE(enclosed.has_value());
    // The gap closed or not: its slab is 10 × 10 × gap, 0.05 mm³.
    EXPECT_NEAR(*enclosed, 2000.0, 0.1);
}

// Solids that do not touch unite into several solids, and that result is
// an input like any other.
TEST(Boolean, ResultOfSeveralSolidsIsAnInput) {
    const std::array apart{box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{2.0, 2.0, 2.0}),
                           box(gp_Pnt{5.0, 0.0, 0.0}, gp_Pnt{7.0, 2.0, 2.0})};
    const Shape pair = made(boolean_union(apart));
    EXPECT_EQ(count(pair, TopAbs_SOLID), 2);
    const Shape slab = box(gp_Pnt{-1.0, -1.0, 1.0}, gp_Pnt{8.0, 3.0, 3.0});
    expect_volume(made(boolean_intersection(pair, slab)), 8.0);
}

/// The tolerance of each vertex and then each edge of `shape`, in the
/// order the kernel explores them.
std::vector<double> tolerances(const Shape& shape) {
    std::vector<double> found;
    const TopoDS_Shape& occt = detail::ShapeAccess::occt(shape);
    for (TopExp_Explorer vertex{occt, TopAbs_VERTEX}; vertex.More(); vertex.Next()) {
        found.push_back(BRep_Tool::Tolerance(TopoDS::Vertex(vertex.Current())));
    }
    for (TopExp_Explorer edge{occt, TopAbs_EDGE}; edge.More(); edge.Next()) {
        found.push_back(BRep_Tool::Tolerance(TopoDS::Edge(edge.Current())));
    }
    return found;
}

// The inputs are as they were: a boolean makes a new shape. Boxes a hair
// apart, each with corners a hair from the other's edges, are the case
// that tests it: the kernel, where it is allowed to, raises the
// tolerances of both inputs' vertices and edges to close the gap, in the
// inputs themselves.
TEST(Boolean, InputsAreUnchanged) {
    const double gap = kModelingTolerance.value() / 2.0;
    const std::array solids{box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0}),
                            box(gp_Pnt{10.0 + gap, 5.0, 0.0}, gp_Pnt{20.0, 15.0, 10.0})};
    const std::vector<double> first = tolerances(solids[0]);
    const std::vector<double> second = tolerances(solids[1]);
    static_cast<void>(made(boolean_union(solids)));
    EXPECT_EQ(tolerances(solids[0]), first);
    EXPECT_EQ(tolerances(solids[1]), second);
    static_cast<void>(made(boolean_difference(solids[0], std::span{solids}.subspan(1))));
    EXPECT_EQ(tolerances(solids[0]), first);
    EXPECT_EQ(tolerances(solids[1]), second);
    expect_volume(solids[0], 1000.0);
}

/// A US 7 comfort-fit ring `width` mm wide and `thickness` mm thick, about
/// Y, its top at +Z.
Shape ring(double width, double thickness) {
    const auto profile = core::profile_outline(core::ProfileKind::ComfortFit, Millimetres{width},
                                               Millimetres{thickness})
                             .value();
    return made(make_shank(core::RingSize::from_us(core::UsRingSize::from_number(7.0).value()),
                           profile, profile));
}

/// What a ball of `radius` centred on a ring's surface adds to it, but for
/// the surface's curve: half of it.
double half_ball(double radius) { return 2.0 * kPi * std::pow(radius, 3) / 3.0; }

// #221: a ball as small as a pavé's bead, centred on the outside of a ring,
// adds half of itself, whether the two may touch or meet exactly. The
// kernel looks for where they meet at steps that are a share of the ring's
// whole turn, and lost it: here it took metal away. The ring's round
// faces, cut into slices for the kernel, are whole again: its four, and
// the ball's.
TEST(Boolean, ASmallBallOnARingAddsWhatStandsOutOfIt) {
    constexpr double kRadius = 0.23;
    const Shape band = ring(5.0, 2.0);
    const double bare = volume(band).value();
    const auto ball = make_bead(Point3{0.040, 0.351, 10.642734},
                                Vector3{0.003743, 0.096707, 0.995306}, Millimetres{2.0 * kRadius});
    for (const Contact contact : {Contact::Exact, Contact::Touching}) {
        const Shape united =
            made(boolean_union(std::array{band, made(ball)}, Interrupt::never(), contact));
        EXPECT_NEAR(volume(united).value() - bare, half_ball(kRadius), 0.002);
        EXPECT_EQ(count(united, TopAbs_SOLID), 1);
        EXPECT_EQ(count(united, TopAbs_FACE), 5);
    }
}

/// How many edges the flat faces of `shape` square to Y have, most first.
std::vector<int> side_edges(const Shape& shape) {
    std::vector<int> edges;
    for (TopExp_Explorer each{detail::ShapeAccess::occt(shape), TopAbs_FACE}; each.More();
         each.Next()) {
        const BRepAdaptor_Surface face{TopoDS::Face(each.Current())};
        if (face.GetType() == GeomAbs_Plane &&
            std::abs(face.Plane().Axis().Direction().Y()) > 0.5) {
            edges.push_back(count(detail::ShapeAccess::wrap(each.Current()), TopAbs_EDGE));
        }
    }
    std::ranges::sort(edges, std::greater{});
    return edges;
}

// A hole in a ring whose outside, a torus, runs over the start of the turn
// about the torus's own circle: the ring's four faces, the hole's wall and
// its floor, and each side of the ring between two whole circles, where the
// slices parted them. The kernel's joining of faces leaves such a hole a
// turn away, outside the face.
TEST(Boolean, AHoleInARingLeavesItsSidesWhole) {
    const Shape band = ring(4.0, 2.2);
    ASSERT_EQ(side_edges(band), (std::vector{2, 2}));
    const std::array tools{made(make_cylinder(Point3{0.3, -0.8, 9.5}, Vector3{0.0, 0.0, 1.0},
                                              Millimetres{0.5}, Millimetres{5.0}))};
    const Shape holed = made(boolean_difference(band, tools));
    EXPECT_EQ(count(holed, TopAbs_FACE), 6);
    EXPECT_EQ(side_edges(holed), (std::vector{2, 2}));
}

// Cutting the inputs' faces into slices leaves the inputs as they were.
TEST(Boolean, ARingIsUnchanged) {
    const Shape band = ring(5.0, 2.0);
    const std::vector<double> before = tolerances(band);
    const auto ball = make_bead(Point3{0.0, 0.0, 10.66}, Vector3{0.0, 0.0, 1.0}, Millimetres{0.46});
    static_cast<void>(made(boolean_union(std::array{band, made(ball)})));
    EXPECT_EQ(tolerances(band), before);
    EXPECT_EQ(count(band, TopAbs_FACE), 4);
}

// #181: the cutters of two 0.8 mm rounds 0.1 mm apart, which lean together
// under the ring they are cut from, leave a solid and nothing beside it. The
// kernel left loose faces too, and called the whole valid: the next
// operation refused it as no solid.
TEST(Boolean, TwoCloseCuttersLeaveOnlyASolid) {
    const auto profile =
        core::profile_outline(core::ProfileKind::Flat, Millimetres{5.0}, Millimetres{2.0}).value();
    const Shape band = made(make_shank(
        core::RingSize::from_us(core::UsRingSize::from_number(7.0).value()), profile, profile));
    const auto cutter = [](const Point3& middle, const Vector3& up) {
        const auto frame = core::Frame::make(middle, up, {.x = up.z, .y = 0.0, .z = -up.x}).value();
        const auto gem = core::Gem::make(core::Cut::RoundBrilliant,
                                         core::GemSize::diameter(Millimetres{0.8}).value(),
                                         core::GemMaterial::Diamond, frame)
                             .value();
        return made(make_cutter(gem, core::CutterSpec::standard()));
    };
    const std::array tools{cutter({.x = -0.215302983, .y = -0.401985794, .z = 10.524636550},
                                  {.x = -0.020452768, .y = 0.0, .z = 0.999790820}),
                           cutter({.x = 0.229667757, .y = 0.378272593, .z = 10.524332882},
                                  {.x = 0.021817353, .y = 0.0, .z = 0.999761973})};
    const Shape left = made(boolean_difference(band, tools));
    EXPECT_TRUE(is_solids(left));
    EXPECT_NEAR(volume(band).value() - volume(left).value(), 0.645, 0.005);
}

// A round face parted for good stays in two: a cylinder with a slot down
// either side has a wall on each, two ends, and three faces to a slot.
TEST(Boolean, ARoundFacePartedByTwoSlotsIsTwoFaces) {
    const Shape post = made(make_cylinder(Point3{0.0, 0.0, 0.0}, Vector3{0.0, 0.0, 1.0},
                                          Millimetres{10.0}, Millimetres{4.0}));
    const std::array slots{box(gp_Pnt{9.0, -0.5, -1.0}, gp_Pnt{11.0, 0.5, 5.0}),
                           box(gp_Pnt{-11.0, -0.5, -1.0}, gp_Pnt{-9.0, 0.5, 5.0})};
    const Shape slotted = made(boolean_difference(post, slots));
    EXPECT_EQ(count(slotted, TopAbs_SOLID), 1);
    EXPECT_EQ(count(slotted, TopAbs_FACE), 10);
    // Each slot, 1 mm wide, runs from 9 mm out to the wall: the area under the
    // arc, less 9 mm².
    const double slot = (0.5 * std::sqrt(100.0 - 0.25)) + (100.0 * std::asin(0.05)) - 9.0;
    expect_volume(slotted, (400.0 * kPi) - (2.0 * 4.0 * slot));
}

// A shape that is not solids is named by its place among the inputs.
// #223: a hole near the edge of a ring left every slice the boolean had worked
// on, for the joined solid was measured loosely and seemed another. Beside it, of
// the same kind, it is the ring's four faces and the hole's wall.
TEST(Boolean, AHoleNearTheEdgeOfARingLeavesItsFacesWhole) {
    const Shape band = ring(5.0, 2.0);
    constexpr double kOuter = 10.6598;
    for (const double along : {2.05, 2.1, 2.15}) {
        SCOPED_TRACE(along);
        const Shape bore =
            made(make_cylinder({.x = 0.3, .y = along, .z = kOuter - 4.0},
                               {.x = 0.0, .y = 0.1, .z = 1.0}, Millimetres{0.8}, Millimetres{6.0}));
        EXPECT_EQ(count(made(boolean_difference(band, std::array{bore})), TopAbs_FACE), 5);
    }
}

TEST(Boolean, RejectsACurveNamingItsPlace) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    const Shape circle =
        made(make_circle(Point3{5.0, 5.0, 5.0}, Vector3{0.0, 0.0, 1.0}, Millimetres{2.0}));
    const auto expect_named = [](const std::expected<Shape, GeometryError>& result,
                                 const std::string& name) {
        expect_rejected(result);
        if (!result.has_value()) {
            EXPECT_EQ(result.error().message.text(), name + " must be a solid");
        }
    };
    expect_named(boolean_union(std::array{cube, circle}), "input 2");
    expect_named(boolean_union(std::array{cube, cube, circle}), "input 3");
    expect_named(boolean_difference(cube, std::array{cube, circle}), "input 3");
    expect_named(boolean_difference(circle, std::array{cube}), "input 1");
    expect_named(boolean_intersection(cube, circle), "input 2");
}

TEST(Boolean, RejectsTooFewInputs) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    expect_rejected(boolean_union(std::array{cube}));
    expect_rejected(boolean_union(std::span<const Shape>{}));
    expect_rejected(boolean_difference(cube, std::span<const Shape>{}));
}

// No shared volume, whether the solids are apart or only touch, is no
// intersection.
TEST(Boolean, RejectsAnIntersectionOfSolidsThatDoNotOverlap) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    expect_rejected(
        boolean_intersection(cube, box(gp_Pnt{20.0, 0.0, 0.0}, gp_Pnt{30.0, 10.0, 10.0})));
    expect_rejected(
        boolean_intersection(cube, box(gp_Pnt{10.0, 0.0, 0.0}, gp_Pnt{20.0, 10.0, 10.0})));
}

// Metal in two pieces, a ball that bridges them and one that misses both: united
// they are two pieces still, which told nothing of the second (#140).
TEST(WhichOverlap, TellsWhichToolsShareVolumeWithASolid) {
    const Shape bar = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{20.0, 2.0, 2.0});
    const std::array slot{box(gp_Pnt{9.5, -1.0, -1.0}, gp_Pnt{10.5, 3.0, 3.0})};
    const Shape metal = made(boolean_difference(bar, slot));
    ASSERT_EQ(solid_count(metal), 2U);
    const auto ball = [](double x, double z) {
        return made(make_sphere({.x = x, .y = 1.0, .z = z}, Millimetres{1.0}));
    };
    const Point3 nowhere{.x = 10.0, .y = 1.0, .z = 1.0};
    const std::array tools{ball(10.0, 2.0), ball(5.0, 3.5), ball(5.0, 2.0), ball(5.0, 2.9)};
    const std::array<std::vector<Point3>, 4> within{
        std::vector{nowhere},                               // Inside it, but in the slot.
        std::vector{Point3{.x = 5.0, .y = 1.0, .z = 3.0}},  // It misses.
        std::vector{Point3{.x = 5.0, .y = 1.0, .z = 1.5}},  // In both: told at once.
        std::vector<Point3>{}};                             // None given: the kernel tells.
    const auto overlap = which_overlap(metal, tools, within, Interrupt::never());
    ASSERT_TRUE(overlap.has_value()) << overlap.error().message.text();
    EXPECT_EQ(*overlap, (std::vector<bool>{true, false, true, true}));
    std::vector<Shape> parts{metal, tools[0], tools[1]};
    EXPECT_EQ(solid_count(made(boolean_union(parts))), 2U);

    std::stop_source source;
    source.request_stop();
    const auto stopped = which_overlap(metal, tools, within, Interrupt{source.get_token()});
    ASSERT_FALSE(stopped.has_value());
    EXPECT_EQ(stopped.error().kind, GeometryErrorKind::Cancelled);
}

// A bead that is in the metal by less than the modeling tolerance holds to it,
// as the exact union that comes next has it; one that only touches does not.
TEST(WhichOverlap, FindsWhatTheModelingToleranceTakesForATouch) {
    const Shape plate = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{20.0, 20.0, 2.0});
    const auto bead = [](double deep) {
        return made(make_sphere({.x = 5.0, .y = 5.0, .z = 2.25 - deep}, Millimetres{0.25}));
    };
    const double hair = kModelingTolerance.value() / 2.0;
    const std::array tools{bead(hair), bead(0.0), bead(-hair)};
    const std::array<std::vector<Point3>, 3> none{};
    const auto overlap = which_overlap(plate, tools, none, Interrupt::never());
    ASSERT_TRUE(overlap.has_value()) << overlap.error().message.text();
    EXPECT_EQ(*overlap, (std::vector<bool>{true, false, false}));
}

// A tool the kernel can intersect in neither way is left to the operation that
// comes next, which may manage it: it is no reason to refuse the others. Here
// one with no bottom, which stands through the metal's top.
TEST(WhichOverlap, TakesAToolItCannotTellOfToShare) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    BRepPrimAPI_MakeBox whole{gp_Pnt{2.0, 2.0, 5.0}, gp_Pnt{4.0, 4.0, 12.0}};
    const BRep_Builder builder;
    TopoDS_Shell shell;
    builder.MakeShell(shell);
    for (TopExp_Explorer face{whole.Shape(), TopAbs_FACE}; face.More(); face.Next()) {
        if (!face.Current().IsSame(whole.BottomFace())) {
            builder.Add(shell, face.Current());
        }
    }
    TopoDS_Solid open;
    builder.MakeSolid(open);
    builder.Add(open, shell);
    const Shape odd = detail::ShapeAccess::wrap(open);
    for (const Contact contact : {Contact::Touching, Contact::Exact}) {
        const auto shared = boolean_intersection(cube, odd, Interrupt::never(), contact);
        ASSERT_FALSE(shared.has_value());
        ASSERT_EQ(shared.error().kind, GeometryErrorKind::KernelFailure);
    }

    const std::array tools{odd, box(gp_Pnt{20.0, 0.0, 0.0}, gp_Pnt{21.0, 1.0, 1.0})};
    const std::array<std::vector<Point3>, 2> none{};
    const auto overlap = which_overlap(cube, tools, none, Interrupt::never());
    ASSERT_TRUE(overlap.has_value()) << overlap.error().message.text();
    EXPECT_EQ(*overlap, (std::vector<bool>{true, false}));
}

TEST(Boolean, RejectsADifferenceThatLeavesNothing) {
    const Shape cube = box(gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 10.0, 10.0});
    const std::array tools{box(gp_Pnt{-1.0, -1.0, -1.0}, gp_Pnt{11.0, 11.0, 11.0})};
    expect_rejected(boolean_difference(cube, tools));
}

}  // namespace
}  // namespace lilivy::geometry
