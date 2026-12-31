// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/thin_metal.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <expected>
#include <numbers>
#include <optional>
#include <span>
#include <stop_token>

#include "lilivy/core/cutter.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/cutter.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/sweep.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using Where = ThinMetal::Where;

/// A plate 12 mm by 10 mm, `thick` mm thick, from the origin up.
Shape plate(double thick = 3.0) {
    return make_box(Millimetres{12.0}, Millimetres{10.0}, Millimetres{thick}).value();
}

/// The seat of a baguette 3 mm by 1 mm, its length `along`, its girdle's
/// middle at `at` and its table facing `up`.
Seat baguette(const core::Point3& at, const core::Vector3& up = {.x = 0.0, .y = 0.0, .z = 1.0},
              const core::Vector3& along = {.x = 1.0, .y = 0.0, .z = 0.0}) {
    const auto frame = core::Frame::make(at, up, along).value();
    const auto gem =
        core::Gem::make(core::Cut::Baguette,
                        core::GemSize::length_width(Millimetres{3.0}, Millimetres{1.0}).value(),
                        core::GemMaterial::Diamond, frame);
    return make_seat(gem.value(), core::CutterSpec::standard()).value();
}

/// The thinnest metal `seats` leave in `metal`, under `kLeastMetal`.
std::optional<ThinMetal> thinnest(const Shape& metal, std::span<const Seat> seats) {
    const auto found = thinnest_metal(metal, seats, kLeastMetal, Interrupt::never());
    EXPECT_TRUE(found.has_value()) << (found ? "" : found.error().message.text());
    return found.value_or(std::nullopt);
}

/// How far below its girdle plane the cutter of `baguette` reaches.
double depth() {
    const auto gem =
        core::Gem::make(core::Cut::Baguette,
                        core::GemSize::length_width(Millimetres{3.0}, Millimetres{1.0}).value(),
                        core::GemMaterial::Diamond, core::Frame::world());
    return -core::cutter_sections(gem.value(), core::CutterSpec::standard()).value().back().z;
}

// #222: two baguettes side by side, their seats 0.05 mm wider all round than
// their girdles. The wall between is what the gap leaves, told where it is
// thinner than can be made, and not where it is thicker or there is none.
TEST(ThinMetal, IsTheWallBetweenTwoSeats) {
    const Shape metal = plate();
    for (const double gap : {0.1005, 0.1018, 0.12}) {
        const std::array seats{baguette({.x = 6.0, .y = 4.0, .z = 2.8}),
                               baguette({.x = 6.0, .y = 5.0 + gap, .z = 2.8})};
        const auto found = thinnest(metal, seats);
        ASSERT_TRUE(found.has_value()) << gap;
        EXPECT_EQ(found->where, Where::BetweenSeats) << gap;
        EXPECT_NEAR(found->thickness.value(), gap - 0.1, 1e-6) << gap;
    }
    // The seats open into each other, their walls meet, or the wall is one
    // a pavé at a gap of 0.15 mm leaves.
    for (const double gap : {0.05, 0.1, 0.13}) {
        const std::array seats{baguette({.x = 6.0, .y = 4.0, .z = 2.8}),
                               baguette({.x = 6.0, .y = 5.0 + gap, .z = 2.8})};
        EXPECT_FALSE(thinnest(metal, seats).has_value()) << gap;
    }
}

// Of several walls the thinnest is told, whichever seats it is between.
TEST(ThinMetal, IsTheThinnestOfSeveral) {
    const std::array seats{
        baguette({.x = 6.0, .y = 2.0, .z = 2.8}), baguette({.x = 6.0, .y = 3.12, .z = 2.8}),
        baguette({.x = 6.0, .y = 4.225, .z = 2.8}), baguette({.x = 6.0, .y = 5.34, .z = 2.8})};
    const auto found = thinnest(plate(), seats);
    ASSERT_TRUE(found.has_value());
    EXPECT_NEAR(found->thickness.value(), 0.005, 1e-6);
}

// The metal between a seat and the side of the piece, or the floor under its
// hole, counts too; a seat that opens the side or the floor leaves none.
TEST(ThinMetal, IsTheWallBetweenASeatAndASide) {
    const Shape metal = plate();
    // The seat's wall is 0.55 mm from the stone's middle.
    for (const auto& [y, wall] : {std::array{0.5505, 0.0005}, std::array{0.56, 0.01}}) {
        const auto found = thinnest(metal, std::array{baguette({.x = 6.0, .y = y, .z = 2.8})});
        ASSERT_TRUE(found.has_value()) << y;
        EXPECT_EQ(found->where, Where::AtASide) << y;
        EXPECT_NEAR(found->thickness.value(), wall, 1e-6) << y;
    }
    for (const double y : {0.4, 0.55, 0.58, 5.0}) {
        EXPECT_FALSE(
            thinnest(metal, std::array{baguette({.x = 6.0, .y = y, .z = 2.8})}).has_value())
            << y;
    }
    const auto floor =
        thinnest(metal, std::array{baguette({.x = 6.0, .y = 5.0, .z = depth() + 0.01})});
    ASSERT_TRUE(floor.has_value());
    EXPECT_EQ(floor->where, Where::AtASide);
    EXPECT_NEAR(floor->thickness.value(), 0.01, 1e-6);
}

// A seat that opens the metal a hair from an edge leaves a thin wall only if
// the metal ends there. Past an edge that slopes away it goes on.
TEST(ThinMetal, IsNotAnEdgeTheMetalGoesOnRound) {
    // 10 mm wide at the top, and wider under it.
    const auto outline = make_polyline(std::array{core::Point3{.x = 0.0, .y = 0.0, .z = 3.0},
                                                  core::Point3{.x = 0.0, .y = 10.0, .z = 3.0},
                                                  core::Point3{.x = 0.0, .y = 14.0, .z = 0.0},
                                                  core::Point3{.x = 0.0, .y = -4.0, .z = 0.0}},
                                       true);
    ASSERT_TRUE(outline.has_value());
    const auto metal = extrude(*outline, {.x = 12.0, .y = 0.0, .z = 0.0}, true);
    ASSERT_TRUE(metal.has_value()) << metal.error().message.text();
    const std::array seat{baguette({.x = 6.0, .y = 0.56, .z = 2.8})};
    EXPECT_FALSE(thinnest(*metal, seat).has_value());
    EXPECT_TRUE(thinnest(plate(), seat).has_value());
}

// What the cutters do above the metal does not count: here a post and a ball
// come within 0.01 mm of each other 3 mm up. Over a plate 2.2 mm thick that is
// air; in one 3.5 mm thick it is a wall.
TEST(ThinMetal, IsMeasuredInsideTheMetal) {
    const std::array seats{
        Seat{
            .cutter = make_cylinder({.x = 4.0, .y = 5.0, .z = -1.0}, {.x = 0.0, .y = 0.0, .z = 1.0},
                                    Millimetres{0.5}, Millimetres{6.0})
                          .value(),
            .hollow = {{.x = 4.0, .y = 5.0, .z = 0.0},
                       {.x = 4.0, .y = 5.0, .z = 2.0},
                       {.x = 4.0, .y = 5.0, .z = 4.0}}},
        Seat{.cutter = make_sphere({.x = 5.51, .y = 5.0, .z = 3.0}, Millimetres{1.0}).value(),
             .hollow = {{.x = 5.51, .y = 5.0, .z = 2.5}, {.x = 5.51, .y = 5.0, .z = 3.5}}}};
    EXPECT_FALSE(thinnest(plate(2.2), seats).has_value());
    const auto found = thinnest(plate(3.5), seats);
    ASSERT_TRUE(found.has_value());
    EXPECT_NEAR(found->thickness.value(), 0.01, 1e-6);
}

/// The seat of a 1 mm round whose girdle's middle is `at`, its table facing
/// `up`.
Seat round_seat(const core::Point3& at, const core::Vector3& up = {.x = 0.0, .y = 0.0, .z = 1.0}) {
    const auto frame = core::Frame::make(at, up, {.x = 0.0, .y = 1.0, .z = 0.0}).value();
    const auto gem = core::Gem::make(core::Cut::RoundBrilliant,
                                     core::GemSize::diameter(Millimetres{1.0}).value(),
                                     core::GemMaterial::Diamond, frame);
    return make_seat(gem.value(), core::CutterSpec::standard()).value();
}

// A seat cut before is a side of the metal, whose outline may be just that of
// the new seat's wall.
TEST(ThinMetal, IsTheWallBesideASeatCutBefore) {
    const Seat before = baguette({.x = 6.0, .y = 4.0, .z = 2.8});
    const auto metal = boolean_difference(plate(), std::array{before.cutter});
    ASSERT_TRUE(metal.has_value());
    const auto found = thinnest(*metal, std::array{baguette({.x = 6.0, .y = 5.105, .z = 2.8})});
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->where, Where::AtASide);
    EXPECT_NEAR(found->thickness.value(), 0.005, 1e-6);
}

/// A bar of `radius` along y, about the origin.
Shape bar(double radius) {
    return make_cylinder({.x = 0.0, .y = -5.0, .z = 0.0}, {.x = 0.0, .y = 1.0, .z = 0.0},
                         Millimetres{radius}, Millimetres{10.0})
        .value();
}

// A round bar is one face all round: a seat opens it at the top, and may
// leave too little of it under the hole.
TEST(ThinMetal, IsTheFloorOfABar) {
    // From the stone's girdle down to the bottom of the hole.
    const double reach = 1.4458;
    // The underside comes 0.0098 mm nearer the floor at its rim than at its
    // middle, 0.02 mm above it.
    const auto found =
        thinnest(bar(3.0), std::array{round_seat({.x = 0.0, .y = 0.0, .z = reach + 0.02 - 3.0})});
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->where, Where::AtASide);
    EXPECT_NEAR(found->thickness.value(), 0.0102, 5e-4);
    EXPECT_FALSE(
        thinnest(bar(3.0), std::array{round_seat({.x = 0.0, .y = 0.0, .z = reach + 0.05 - 3.0})})
            .has_value());
}

// Where the hole comes out of the underside at its rim, what is left of its
// floor thins out to nothing: its middle tells, and not the edges.
TEST(ThinMetal, IsTheMiddleOfAFloorThatOpens) {
    const double reach = 1.4458;
    const auto found =
        thinnest(bar(1.0), std::array{round_seat({.x = 0.0, .y = 0.0, .z = reach + 0.01 - 1.0})});
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->where, Where::AtASide);
    EXPECT_NEAR(found->thickness.value(), 0.01, 1e-3);
}

// The floor under a hole that leans is thinnest at its rim, 0.25 mm from the
// middle: leaning by 0.1 rad, 0.025 mm thinner than there.
TEST(ThinMetal, IsTheFloorUnderTheRimOfAHole) {
    const double reach = 1.4458;
    const double lean = 0.1;
    const core::Vector3 up{.x = std::sin(lean), .y = 0.0, .z = std::cos(lean)};
    // The floor's middle is 0.03 mm above the underside.
    const Seat seat =
        round_seat({.x = 6.0 + (reach * up.x), .y = 5.0, .z = 0.03 + (reach * up.z)}, up);
    const auto found = thinnest(plate(2.0), std::array{seat});
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->where, Where::AtASide);
    EXPECT_NEAR(found->thickness.value(), 0.03 - (0.25 * std::sin(lean)), 1e-3);
}

// Stones that lean apart, as on a narrow ring, have holes that draw together
// down to their bottoms, and there alone is the metal between them thin.
TEST(ThinMetal, IsTheWallBetweenTheBottomsOfTwoHoles) {
    const double reach = 1.4458;
    const double lean = 0.22;
    const auto at = [&](double bottom, double side) {
        const core::Vector3 up{.x = side * std::sin(lean), .y = 0.0, .z = std::cos(lean)};
        return round_seat({.x = bottom + (reach * up.x), .y = 5.0, .z = 1.4 + (reach * up.z)}, up);
    };
    // Between the holes' rims, each 0.25 mm from its middle.
    const auto rims = [&](double wall) {
        const double half = (0.25 * std::cos(lean)) + (wall / 2.0);
        return std::array{at(6.0 - half, -1.0), at(6.0 + half, 1.0)};
    };
    const auto found = thinnest(plate(), rims(0.01));
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->where, Where::BetweenSeats);
    EXPECT_NEAR(found->thickness.value(), 0.01, 0.005);
    EXPECT_FALSE(thinnest(plate(), rims(0.03)).has_value());
}

// On a round face seats lean together, and may meet below a fin that stands
// between them at the top.
TEST(ThinMetal, IsAFinAboveWhereTwoSeatsMeet) {
    const auto at = [](double angle) {
        const core::Vector3 up{.x = std::sin(angle), .y = 0.0, .z = std::cos(angle)};
        return round_seat({.x = 4.834 * up.x, .y = 0.0, .z = 4.834 * up.z}, up);
    };
    const double half = std::asin(1.1 / 2.0 / 4.834);
    const auto found = thinnest(bar(5.0), std::array{at(-half), at(half)});
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->where, Where::BetweenSeats);
}

// Where two round seats run into each other, or one opens a side, the metal
// thins out to an edge. That is how they meet, and nothing to tell of.
TEST(ThinMetal, IsNotTheEdgeWhereSeatsMeet) {
    for (const double apart : {1.05, 1.09, 1.1}) {
        const std::array seats{round_seat({.x = 5.0, .y = 5.0, .z = 2.8}),
                               round_seat({.x = 5.0 + apart, .y = 5.0, .z = 2.8})};
        EXPECT_FALSE(thinnest(plate(), seats).has_value()) << apart;
    }
    for (const double y : {0.3, 0.5, 0.54}) {
        EXPECT_FALSE(
            thinnest(plate(), std::array{round_seat({.x = 5.0, .y = y, .z = 2.8})}).has_value())
            << y;
    }
}

// Nor of the edge where the slope of a long stone's seat, 26° from level at
// its ends, comes out of the underside of a sheet, whatever its height.
TEST(ThinMetal, IsNotTheEdgeOfAnOpenBack) {
    for (const double z : {0.3, 0.31, 0.32, 0.33, 0.34, 0.35}) {
        EXPECT_FALSE(
            thinnest(plate(), std::array{baguette({.x = 6.0, .y = 5.0, .z = z})}).has_value())
            << z;
    }
}

// A wall of even thickness is one though the seat opens another side of the
// metal right beside it: here a baguette's long side, and a slab at its end.
TEST(ThinMetal, IsTheSlabBesideAnOpening) {
    const auto found = thinnest(plate(), std::array{baguette({.x = 1.56, .y = 0.3, .z = 2.8})});
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->where, Where::AtASide);
    EXPECT_NEAR(found->thickness.value(), 0.01, 1e-6);
}

// A cabochon's seat has a flat floor round its hole, 0.05 mm under the
// stone's base, which carries the stone.
TEST(ThinMetal, IsTheLedgeUnderACabochon) {
    const auto at = [](double z) {
        const auto frame =
            core::Frame::make({.x = 6.0, .y = 5.0, .z = z}, {.x = 0.0, .y = 0.0, .z = 1.0},
                              {.x = 1.0, .y = 0.0, .z = 0.0});
        const auto gem = core::Gem::make(core::Cut::RoundCabochon,
                                         core::GemSize::diameter(Millimetres{5.0}).value(),
                                         core::GemMaterial::Diamond, frame.value());
        return make_seat(gem.value(), core::CutterSpec::standard()).value();
    };
    const auto found = thinnest(plate(), std::array{at(0.06)});
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->where, Where::AtASide);
    EXPECT_NEAR(found->thickness.value(), 0.01, 1e-6);
    EXPECT_FALSE(thinnest(plate(), std::array{at(0.1)}).has_value());
}

// The same of two flat walls that lean together and meet halfway down them.
TEST(ThinMetal, IsTheFinOverTwoWallsThatMeet) {
    const double lean = 0.1;
    const auto at = [&](double y, double side) {
        return baguette({.x = 6.0, .y = y, .z = 2.8},
                        {.x = 0.0, .y = side * std::sin(lean), .z = std::cos(lean)});
    };
    // The walls overlap by 0.01 mm at the girdles and part by 0.02 mm for each
    // tenth above.
    const double apart = (1.1 * std::cos(lean)) - 0.01;
    const auto found = thinnest(plate(), std::array{at(4.0, -1.0), at(4.0 + apart, 1.0)});
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->where, Where::BetweenSeats);
}

// A side the seat's wall runs nearly along is a wall to where it is a fin
// 0.3 mm from its end: here they meet at 3°.
TEST(ThinMetal, IsAWallThatThinsSlowly) {
    const double turn = 3.0 * std::numbers::pi / 180.0;
    const auto found = thinnest(
        plate(),
        std::array{baguette({.x = 6.0, .y = 0.57, .z = 2.8}, {.x = 0.0, .y = 0.0, .z = 1.0},
                            {.x = std::cos(turn), .y = std::sin(turn), .z = 0.0})});
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->where, Where::AtASide);
    EXPECT_GT(found->thickness.value(), 0.3 * std::tan(turn) * 0.99);
}

// A corner of a seat that nears a slope is no wall: here the rim of a flat
// floor, 0.01 mm from a side that leans 37° from level under it.
TEST(ThinMetal, IsNotACornerNearASlope) {
    const auto outline = make_polyline(std::array{core::Point3{.x = 0.0, .y = 0.0, .z = 0.0},
                                                  core::Point3{.x = 0.0, .y = 10.0, .z = 0.0},
                                                  core::Point3{.x = 0.0, .y = 14.0, .z = 3.0},
                                                  core::Point3{.x = 0.0, .y = 0.0, .z = 3.0}},
                                       true);
    ASSERT_TRUE(outline.has_value());
    const auto metal = extrude(*outline, {.x = 12.0, .y = 0.0, .z = 0.0}, true);
    ASSERT_TRUE(metal.has_value()) << metal.error().message.text();
    const Seat post{
        .cutter = make_cylinder({.x = 6.0, .y = 10.8167, .z = 1.0}, {.x = 0.0, .y = 0.0, .z = 1.0},
                                Millimetres{0.5}, Millimetres{5.0})
                      .value(),
        .hollow = {{.x = 6.0, .y = 10.8167, .z = 1.1},
                   {.x = 6.0, .y = 10.8167, .z = 1.2},
                   {.x = 6.0, .y = 10.8167, .z = 1.3}}};
    EXPECT_FALSE(thinnest(*metal, std::array{post}).has_value());
}

// Air is not metal, however little of it is between two seats.
TEST(ThinMetal, IsNotTheAirBetweenTwoSolids) {
    const auto slit =
        extrude(*make_polyline(std::array{core::Point3{.x = -1.0, .y = 4.995, .z = -1.0},
                                          core::Point3{.x = -1.0, .y = 5.005, .z = -1.0},
                                          core::Point3{.x = -1.0, .y = 5.005, .z = 4.0},
                                          core::Point3{.x = -1.0, .y = 4.995, .z = 4.0}},
                               true),
                {.x = 14.0, .y = 0.0, .z = 0.0}, true);
    ASSERT_TRUE(slit.has_value());
    const auto halves = boolean_difference(plate(), std::array{*slit});
    ASSERT_TRUE(halves.has_value());
    ASSERT_EQ(solid_count(*halves), 2U);
    EXPECT_FALSE(thinnest(*halves, std::array{baguette({.x = 6.0, .y = 4.449, .z = 2.8}),
                                              baguette({.x = 6.0, .y = 5.551, .z = 2.8})})
                     .has_value());
}

// A seat that misses the metal leaves nothing thin, however near it passes.
TEST(ThinMetal, IsNotBesideTheMetal) {
    const std::array seats{baguette({.x = 6.0, .y = -0.56, .z = 2.8}),
                           baguette({.x = 6.0, .y = -1.67, .z = 2.8})};
    EXPECT_FALSE(thinnest(plate(), seats).has_value());
    EXPECT_FALSE(thinnest(plate(), {}).has_value());
}

TEST(ThinMetal, RefusesWhatIsNoSolidAndStops) {
    const auto line = make_line({.x = 0.0, .y = 0.0, .z = 0.0}, {.x = 1.0, .y = 0.0, .z = 0.0});
    ASSERT_TRUE(line.has_value());
    const std::array seats{baguette({.x = 6.0, .y = 4.0, .z = 2.8})};
    const auto refused = thinnest_metal(*line, seats, kLeastMetal, Interrupt::never());
    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error().kind, GeometryErrorKind::InvalidArgument);

    std::stop_source source;
    source.request_stop();
    const auto stopped = thinnest_metal(plate(), seats, kLeastMetal, Interrupt{source.get_token()});
    ASSERT_FALSE(stopped.has_value());
    EXPECT_EQ(stopped.error().kind, GeometryErrorKind::Cancelled);
}

}  // namespace
}  // namespace lilivy::geometry
