// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/cutter.hpp"

#include <gtest/gtest.h>
#include <BRep_Tool.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <numbers>
#include <optional>
#include <span>
#include <stop_token>
#include <vector>

#include "lilivy/core/cutter.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/display.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/gem.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/ring.hpp"
#include "lilivy/geometry/setting.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Cut;
using core::CutterSpec;
using core::Frame;
using core::Gem;
using core::Millimetres;

/// Volumes agree with their formulas, and a stone's with the part of it
/// its cutter holds, to this share of the volume: the kernel's booleans and
/// its integration of curved faces round only far below it.
constexpr double kRelative = 1e-6;

Gem stone(Cut cut, double size, const Frame& frame = Frame::world()) {
    return Gem::make(cut, core::GemSize::diameter(Millimetres{size}).value(),
                     core::GemMaterial::Diamond, frame)
        .value();
}

double volume_of(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << (shape ? "" : shape.error().message.text());
    if (!shape) {
        return 0.0;
    }
    const auto enclosed = volume(*shape);
    EXPECT_TRUE(enclosed.has_value());
    return enclosed.value_or(0.0);
}

/// The volume `profile` encloses turned about its axis between the heights
/// `low` and `high`: a frustum for each slice of its outside.
double turned_volume(const core::CutterProfile& profile, double low, double high) {
    double sum = 0.0;
    for (std::size_t at = 1; at + 2 < profile.points.size(); ++at) {
        const core::ProfilePoint& upper = profile.points.at(at);
        const core::ProfilePoint& lower = profile.points.at(at + 1);
        const double top = std::min(upper.z, high);
        const double bottom = std::max(lower.z, low);
        if (upper.z <= lower.z || top <= bottom) {
            continue;
        }
        const auto radius_at = [&](double z) {
            return upper.radius +
                   ((upper.z - z) / (upper.z - lower.z) * (lower.radius - upper.radius));
        };
        const double r_top = radius_at(top);
        const double r_bottom = radius_at(bottom);
        sum += std::numbers::pi * (top - bottom) *
               ((r_top * r_top) + (r_top * r_bottom) + (r_bottom * r_bottom)) / 3.0;
    }
    return sum;
}

// Every cut's cutter is a valid solid, larger than its stone; a turned one
// encloses what its profile does, turned (an oval cabochon's stretched to
// its length).
TEST(Cutter, EveryCutMakesASolid) {
    for (const core::CutFacts& each : core::kCuts) {
        const Gem gem = stone(each.cut, 6.0);
        const auto cutter = make_cutter(gem, CutterSpec::standard());
        ASSERT_TRUE(cutter.has_value()) << each.key << ": " << cutter.error().message.text();
        EXPECT_TRUE(is_solids(*cutter)) << each.key;
        const double enclosed = volume_of(cutter);
        EXPECT_GT(enclosed, core::volume(gem)) << each.key;
        if (const auto profile = core::cutter_profile(gem, CutterSpec::standard())) {
            const double stretch = gem.size().length().value() / gem.size().width().value();
            const double expected =
                turned_volume(*profile, profile->points.back().z, profile->points.front().z) *
                stretch;
            EXPECT_NEAR(enclosed, expected, expected * kRelative) << each.key;
        }
    }
}

/// The area `points` enclose, by the shoelace formula.
double area_of(const std::vector<core::Point2>& points) {
    double twice = 0.0;
    for (std::size_t at = 0; at < points.size(); ++at) {
        const core::Point2& here = points.at(at);
        const core::Point2& next = points.at((at + 1) % points.size());
        twice += (here.x * next.y) - (next.x * here.y);
    }
    return twice / 2.0;
}

/// The volume of the ruled cutter `sections` describe, each point joined
/// to the same point of the next section by a straight line: between two
/// sections, the prismatoid's h (A0 + 4 Am + A1) / 6, exact where every
/// section between them is the points' halfway mix, as on a ruled wall.
double ruled_volume(const std::vector<core::CutterSection>& sections) {
    double sum = 0.0;
    for (std::size_t at = 0; at + 1 < sections.size(); ++at) {
        const auto& upper = sections.at(at).outline.points;
        const auto& lower = sections.at(at + 1).outline.points;
        std::vector<core::Point2> middle;
        for (std::size_t index = 0; index < upper.size(); ++index) {
            middle.push_back({.x = (upper.at(index).x + lower.at(index).x) / 2.0,
                              .y = (upper.at(index).y + lower.at(index).y) / 2.0});
        }
        const double height = sections.at(at).z - sections.at(at + 1).z;
        sum += height * (area_of(upper) + (4.0 * area_of(middle)) + area_of(lower)) / 6.0;
    }
    return sum;
}

// A cutter that is not turned is the ruled cutter its sections describe:
// each section the one above it scaled, so each wall is flat and the
// prismatoid formula gives its volume exactly.
TEST(Cutter, FlatWallsAreTheRuledOnes) {
    for (const core::CutFacts& each : core::kCuts) {
        const Gem gem = stone(each.cut, 6.0);
        const auto sections = core::cutter_sections(gem, CutterSpec::standard());
        if (!sections) {
            continue;
        }
        const double ruled = ruled_volume(*sections);
        const double enclosed = volume_of(make_cutter(gem, CutterSpec::standard()));
        EXPECT_NEAR(enclosed, ruled, ruled * 1e-9) << each.key;
    }
}

// Every cut's cutter meshes for display, as the `cutter` command does.
TEST(Cutter, EveryCutMeshes) {
    for (const core::CutFacts& each : core::kCuts) {
        const auto cutter = make_cutter(stone(each.cut, 6.0), CutterSpec::standard());
        ASSERT_TRUE(cutter.has_value()) << each.key;
        const auto shown = display(*cutter, Millimetres{0.05});
        ASSERT_TRUE(shown.has_value()) << each.key;
        EXPECT_FALSE(shown->mesh.positions.empty()) << each.key;
    }
}

// The cutter holds its whole stone: what they share is the stone, one
// cut of each family, one of them placed away from the origin and tilted.
// (Not "the stone less its cutter is empty", which `boolean_difference`
// refuses by design.)
TEST(Cutter, SharesTheWholeStone) {
    const Frame tilted = Frame::make({.x = 3.0, .y = -1.0, .z = 2.0},
                                     {.x = 0.2, .y = 0.3, .z = 1.0}, {.x = 1.0, .y = 0.0, .z = 0.0})
                             .value();
    const std::array stones{stone(Cut::RoundBrilliant, 6.5, tilted), stone(Cut::Oval, 7.0),
                            stone(Cut::Emerald, 7.0), stone(Cut::RoundCabochon, 6.0)};
    for (const Gem& gem : stones) {
        const auto solid = make_gem(gem);
        const auto cutter = make_cutter(gem, CutterSpec::standard());
        ASSERT_TRUE(solid.has_value() && cutter.has_value()) << core::facts(gem.cut()).key;
        const double shared = volume_of(boolean_intersection(*solid, *cutter));
        const double whole = volume_of(solid);
        EXPECT_NEAR(shared, whole, whole * kRelative) << core::facts(gem.cut()).key;
    }
}

// A plate less a round stone's cutter, its girdle 1.5 mm up in a plate 2
// mm thick: the seat goes through, and takes out what the cutter's profile
// encloses between the plate's faces.
TEST(Cutter, CutsASeatInAPlate) {
    const Frame frame = Frame::make({.x = 5.0, .y = 5.0, .z = 1.5}, {.x = 0.0, .y = 0.0, .z = 1.0},
                                    {.x = 1.0, .y = 0.0, .z = 0.0})
                            .value();
    const Gem gem = stone(Cut::RoundBrilliant, 6.5, frame);
    const auto plate = make_box(Millimetres{10.0}, Millimetres{10.0}, Millimetres{2.0});
    const auto cutter = make_cutter(gem, CutterSpec::standard());
    ASSERT_TRUE(plate.has_value() && cutter.has_value());
    const auto profile = core::cutter_profile(gem, CutterSpec::standard());
    ASSERT_TRUE(profile.has_value());
    // The cutter reaches past both faces, so the seat is all of the plate's
    // thickness: from 1.5 mm below the girdle to 0.5 mm above it.
    ASSERT_LT(profile->points.back().z, -1.5);
    ASSERT_GT(profile->points.front().z, 0.5);
    const double seat = turned_volume(*profile, -1.5, 0.5);
    const std::array tools{*cutter};
    const double left = volume_of(boolean_difference(*plate, tools));
    EXPECT_NEAR(left, 200.0 - seat, 200.0 * kRelative);
}

// #221: the melee sizes too, whose walls lie near the stone's size apart.
// Moved out by the clearance, the two short sides of a small heart's cleft
// crossed, and no cutter came of it.
TEST(Cutter, AMeleeHeartsIsASolid) {
    for (const double size : {0.5, 1.0, 1.9}) {
        const auto cutter = make_cutter(stone(Cut::Heart, size), CutterSpec::standard());
        ASSERT_TRUE(cutter.has_value()) << size << ": " << cutter.error().message.text();
        EXPECT_TRUE(is_solids(*cutter)) << size;
    }
}

// The seam of a turned cutter's walls lies between the stone's x and y,
// along which its neighbours stand: each corner of the solid, all on the
// seam, is as far out along the one as along the other.
TEST(Cutter, ATurnedOnesSeamLiesOffTheStonesAxes) {
    const auto cutter = make_cutter(stone(Cut::RoundBrilliant, 1.0), CutterSpec::standard());
    ASSERT_TRUE(cutter.has_value()) << cutter.error().message.text();
    int corners = 0;
    for (TopExp_Explorer each{detail::ShapeAccess::occt(*cutter), TopAbs_VERTEX}; each.More();
         each.Next()) {
        const gp_Pnt corner = BRep_Tool::Pnt(TopoDS::Vertex(each.Current()));
        EXPECT_NEAR(corner.X(), corner.Y(), 1e-9);
        ++corners;
    }
    EXPECT_GT(corners, 0);
}

/// A US 7 comfort-fit ring 5 mm wide and 2 mm thick, about Y.
Shape ring() {
    const auto profile =
        core::profile_outline(core::ProfileKind::ComfortFit, Millimetres{5.0}, Millimetres{2.0})
            .value();
    return make_shank(core::RingSize::from_us(core::UsRingSize::from_number(7.0).value()), profile,
                      profile)
        .value();
}

/// The seat of a 1 mm round whose girdle's middle is `middle`, whose table
/// faces `up`, and whose x is `along`.
Seat round_seat(const core::Point3& middle,
                const core::Vector3& up = {.x = 0.0, .y = 0.0, .z = 1.0},
                const core::Vector3& along = {.x = 1.0, .y = 0.0, .z = 0.0}) {
    const Frame frame = Frame::make(middle, up, along).value();
    return make_seat(stone(Cut::RoundBrilliant, 1.0, frame), CutterSpec::standard()).value();
}

/// How many of the points of `seat` lie inside `metal`.
std::ptrdiff_t shut(const Shape& metal, const Seat& seat) {
    const auto inside = points_inside(metal, seat.hollow);
    EXPECT_TRUE(inside.has_value());
    return inside ? std::ranges::count(*inside, true) : -1;
}

// Every cut's seat has points to look at, all of them inside its cutter.
TEST(MakeSeat, ItsHollowIsInsideItsCutter) {
    for (const core::CutFacts& each : core::kCuts) {
        const auto seat = make_seat(stone(each.cut, 6.0), CutterSpec::standard());
        ASSERT_TRUE(seat.has_value()) << each.key << ": " << seat.error().message.text();
        EXPECT_FALSE(seat->hollow.empty()) << each.key;
        EXPECT_EQ(shut(seat->cutter, *seat), std::ssize(seat->hollow)) << each.key;
    }
}

// The hollow is seen in thin metal too, whatever the stone's size and
// however deep it sits: in a sheet of 0.3 mm, sunk as a pavé sinks its
// stones and level with the surface.
TEST(MakeSeat, ItsHollowIsSeenInAThinSheet) {
    const auto sheet = make_box(Millimetres{20.0}, Millimetres{20.0}, Millimetres{0.3});
    ASSERT_TRUE(sheet.has_value());
    for (const double size : {1.0, 2.0, 5.0, 8.0}) {
        for (const double sunk : {0.0, 0.166}) {
            const Frame frame =
                Frame::make({.x = 10.0, .y = 10.0, .z = 0.3 - (sunk * size)},
                            {.x = 0.0, .y = 0.0, .z = 1.0}, {.x = 1.0, .y = 0.0, .z = 0.0})
                    .value();
            const auto seat =
                make_seat(stone(Cut::RoundBrilliant, size, frame), CutterSpec::standard());
            ASSERT_TRUE(seat.has_value()) << size;
            EXPECT_GT(shut(*sheet, *seat), 0) << size << " mm, sunk by " << sunk;
        }
    }
}

// #221: three seats that run into each other by a hair, as a pavé's closer
// than 0.1 mm do, are all cut: together they take what one takes three
// times, but for the hairs. The kernel lost one, two or all of them, and
// called what it left valid. A seat that is cut leaves the middle of its
// stone open.
TEST(CutSeats, CutsEachOfThreeThatRunIntoEachOther) {
    const Shape band = ring();
    const double whole = volume_of(band);
    // Where `pave round 1 0.04` lays three, their walls 0.55 mm from the
    // middle of each, 1.05 mm apart.
    const std::array seats{round_seat({.x = -0.499014074, .y = -0.314690745, .z = 10.467364656},
                                      {.x = -0.047421740, .y = -0.090982685, .z = 0.994722740},
                                      {.x = 0.998874956, .y = -0.004319417, .z = 0.047224613}),
                           round_seat({.x = 0.556905089, .y = -0.314597226, .z = 10.464452860},
                                      {.x = 0.052923262, .y = -0.090955647, .z = 0.994447685},
                                      {.x = 0.998598582, .y = 0.004820425, .z = -0.052703274}),
                           round_seat({.x = 0.028961454, .y = 0.572186969, .z = 10.445901448},
                                      {.x = 0.002734307, .y = 0.165429417, .z = 0.986217842},
                                      {.x = 0.999996262, .y = -0.000452337, .z = -0.002696633})};
    const double one =
        whole - volume_of(cut_seats(band, std::span{seats}.first(1), Interrupt::never()));
    EXPECT_GT(one, 0.5);
    const auto cut = cut_seats(band, seats, Interrupt::never());
    ASSERT_TRUE(cut.has_value()) << cut.error().message.text();
    EXPECT_NEAR(whole - volume_of(cut), 3.0 * one, 0.05);
    for (const Seat& seat : seats) {
        EXPECT_GT(shut(band, seat), 0);
        EXPECT_EQ(shut(*cut, seat), 0);
    }
}

// Two stones level with a ring, 0.096 mm apart, their seats a hair into each
// other: each takes its whole seat. Within the modeling tolerance the kernel
// took little more than one, with nothing left in the hollow of either to
// show it; so the seats are cut exactly first.
TEST(CutSeats, CutsTwoLevelWithTheMetalExactly) {
    const Shape band = ring();
    const double whole = volume_of(band);
    const std::array seats{round_seat({.x = 3.042474513, .y = 0.17, .z = 10.195523283},
                                      {.x = 0.285952225, .y = 0.0, .z = 0.958243876},
                                      {.x = 0.958243876, .y = 0.0, .z = -0.285952225}),
                           round_seat({.x = 4.073271997, .y = 0.17, .z = 9.829231985},
                                      {.x = 0.382833508, .y = 0.0, .z = 0.923817355},
                                      {.x = 0.923817355, .y = 0.0, .z = -0.382833508})};
    const double one =
        whole - volume_of(cut_seats(band, std::span{seats}.first(1), Interrupt::never()));
    EXPECT_GT(one, 0.3);
    EXPECT_NEAR(whole - volume_of(cut_seats(band, seats, Interrupt::never())), 2.0 * one, 0.01);
}

// Three that the kernel loses one of at once, exactly and within the modeling
// tolerance: they come out one after another.
TEST(CutSeats, CutsThreeOneAfterAnother) {
    const Shape band = ring();
    const double whole = volume_of(band);
    const std::array seats{round_seat({.x = 6.07983577093377, .y = -0.01, .z = 8.51626147621327},
                                      {.x = 0.58103516053731, .y = 0.0, .z = 0.81387845666253},
                                      {.x = 0.81387845666253, .y = 0.0, .z = -0.58103516053731}),
                           round_seat({.x = 6.91772834862977, .y = -0.01, .z = 7.8508691892888},
                                      {.x = 0.66111052223081, .y = 0.0, .z = 0.75028852943099},
                                      {.x = 0.75028852943099, .y = 0.0, .z = -0.66111052223081}),
                           round_seat({.x = 6.50729244651076, .y = 0.9383, .z = 8.19428200322298},
                                      {.x = 0.62188615840537, .y = 0.0, .z = 0.78310765925498},
                                      {.x = 0.78310765925498, .y = 0.0, .z = -0.62188615840537})};
    double each = 0.0;
    for (const Seat& seat : seats) {
        each += whole - volume_of(cut_seats(band, std::array{seat}, Interrupt::never()));
    }
    EXPECT_GT(each, 1.5);
    EXPECT_NEAR(whole - volume_of(cut_seats(band, seats, Interrupt::never())), each, 0.02);
}

// A bead is united with metal whose slices come out invalid, on which the
// union fails: it is made of the metal as it is. Here three seats that run
// into each other, the bead between them.
TEST(CutSeats, ABooleanThatFailsOnSlicesIsMadeOfTheWholeSolids) {
    const std::array seats{round_seat({.x = -9.76524876269632, .y = -0.4, .z = -3.81444375229442},
                                      {.x = -0.93146079375324, .y = 0.0, .z = -0.36384170967686},
                                      {.x = -0.36384170967686, .y = 0.0, .z = 0.93146079375324}),
                           round_seat({.x = -10.10109475218628, .y = -0.4, .z = -2.80676848780137},
                                      {.x = -0.96349555083431, .y = 0.0, .z = -0.26772434241677},
                                      {.x = -0.26772434241677, .y = 0.0, .z = 0.96349555083431}),
                           round_seat({.x = -9.94594156038016, .y = 0.5396, .z = -3.3148621410645},
                                      {.x = -0.94869622326929, .y = 0.0, .z = -0.31618898771873},
                                      {.x = -0.31618898771873, .y = 0.0, .z = 0.94869622326929})};
    const auto metal = cut_seats(ring(), seats, Interrupt::never());
    ASSERT_TRUE(metal.has_value()) << metal.error().message.text();
    const auto bead =
        make_bead({.x = -10.11291209567555, .y = 0.0, .z = -3.37051140290299},
                  {.x = -0.94869622326929, .y = 0.0, .z = -0.31618898771873}, Millimetres{0.35});
    ASSERT_TRUE(bead.has_value());
    const auto set = boolean_union(std::array{*metal, *bead}, Interrupt::never(), Contact::Exact);
    ASSERT_TRUE(set.has_value()) << set.error().message.text();
    const double added = volume_of(set) - volume_of(metal);
    EXPECT_GT(added, 0.5 * volume_of(bead));
    EXPECT_LT(added, volume_of(bead));
}

/// A plate 10 mm square and 2 mm thick, and two seats of a millimetre
/// through it.
struct Plate {
    Shape metal;
    std::array<Seat, 2> seats;
};

Plate plate() {
    const auto drill = [](double x) {
        return Seat{
            .cutter = make_cylinder({.x = x, .y = 5.0, .z = -1.0}, {.x = 0.0, .y = 0.0, .z = 1.0},
                                    Millimetres{0.5}, Millimetres{4.0})
                          .value(),
            .hollow = {{.x = x, .y = 5.0, .z = 1.0}}};
    };
    return {.metal = make_box(Millimetres{10.0}, Millimetres{10.0}, Millimetres{2.0}).value(),
            .seats = {drill(3.0), drill(7.0)}};
}

// A seat whose middle stays shut, whatever way it is cut, is a refusal that
// says why, not metal with a seat missing: here a cutter that misses the
// middle it is said to open.
TEST(CutSeats, RefusesMetalWithASeatMissing) {
    Plate work = plate();
    EXPECT_TRUE(cut_seats(work.metal, work.seats, Interrupt::never()).has_value());
    work.seats[1].hollow.front().x = 5.0;
    const auto cut = cut_seats(work.metal, work.seats, Interrupt::never());
    ASSERT_FALSE(cut.has_value());
    EXPECT_EQ(cut.error().kind, GeometryErrorKind::KernelFailure);
    EXPECT_EQ(cut.error().message.text(),
              "not every seat came out: the stones stand too close together");
}

// The same for a stone set with its girdle level with the metal, as `gem`
// and a halo set them: the middle of its girdle is on the metal's surface,
// open whether the seat is cut or not. Here the kernel's loss of one of two
// is a cutter that misses the metal.
TEST(CutSeats, RefusesALostSeatOfAStoneLevelWithTheMetal) {
    const Shape metal = plate().metal;
    std::array seats{round_seat({.x = 3.0, .y = 5.0, .z = 2.0}),
                     round_seat({.x = 7.0, .y = 5.0, .z = 2.0})};
    EXPECT_TRUE(cut_seats(metal, seats, Interrupt::never()).has_value());
    seats[1].cutter = round_seat({.x = 17.0, .y = 5.0, .z = 2.0}).cutter;
    const auto cut = cut_seats(metal, seats, Interrupt::never());
    ASSERT_FALSE(cut.has_value());
    EXPECT_EQ(cut.error().kind, GeometryErrorKind::KernelFailure);
}

// A seat whose wall runs out of the metal's side by a tenth of a micrometre
// is cut, alone as among others: cut exactly it comes out invalid, within
// the modeling tolerance the two touch.
TEST(CutSeats, CutsASeatAHairOverTheMetalsSide) {
    const Shape metal = plate().metal;
    const auto profile =
        core::cutter_profile(stone(Cut::RoundBrilliant, 1.0), CutterSpec::standard());
    ASSERT_TRUE(profile.has_value());
    const double wall = profile->points.at(1).radius;
    const std::array seats{round_seat({.x = 5.0, .y = wall - 1e-7, .z = 1.0}),
                           round_seat({.x = 5.0, .y = 5.0, .z = 1.0})};
    ASSERT_FALSE(
        boolean_difference(metal, std::array{seats[0].cutter}, Interrupt::never(), Contact::Exact)
            .has_value());
    const double whole = volume_of(metal);
    const double one =
        whole - volume_of(cut_seats(metal, std::span{seats}.last(1), Interrupt::never()));
    EXPECT_GT(one, 0.5);
    EXPECT_NEAR(whole - volume_of(cut_seats(metal, std::span{seats}.first(1), Interrupt::never())),
                one, 1e-4);
    EXPECT_NEAR(whole - volume_of(cut_seats(metal, seats, Interrupt::never())), 2.0 * one, 1e-4);
}

// Seats that take all of the metal, and a stop, are refused as a difference
// refuses them.
TEST(CutSeats, RefusesAsADifferenceDoes) {
    const Plate work = plate();
    const auto speck = make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0});
    const auto slab = make_box(Millimetres{2.0}, Millimetres{2.0}, Millimetres{2.0});
    ASSERT_TRUE(speck.has_value() && slab.has_value());
    const Seat all{.cutter = *slab, .hollow = {{.x = 0.5, .y = 0.5, .z = 0.5}}};
    const auto nothing = cut_seats(*speck, std::array{all, all}, Interrupt::never());
    ASSERT_FALSE(nothing.has_value());
    EXPECT_EQ(nothing.error().kind, GeometryErrorKind::InvalidArgument);

    std::stop_source source;
    source.request_stop();
    const auto stopped = cut_seats(work.metal, work.seats, Interrupt{source.get_token()});
    ASSERT_FALSE(stopped.has_value());
    EXPECT_EQ(stopped.error().kind, GeometryErrorKind::Cancelled);
}

}  // namespace
}  // namespace lilivy::geometry
