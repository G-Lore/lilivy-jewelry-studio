// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/setting.hpp"

#include <gtest/gtest.h>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <gp_Pnt.hxx>

#include <cmath>
#include <expected>
#include <limits>
#include <numbers>
#include <stop_token>
#include <string>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/gem.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Cut;
using core::Frame;
using core::Gem;
using core::Millimetres;
using core::ProngSpec;

/// What a gem and its head may share, in cubic millimetres: the prongs
/// touch the girdle and cut nothing out of it, so only the kernel's
/// rounding where they touch.
constexpr double kShared = 1e-6;

Gem stone(Cut cut, double size) {
    return Gem::make(cut, core::GemSize::diameter(Millimetres{size}).value(),
                     core::GemMaterial::Diamond, Frame::world())
        .value();
}

int solids_in(const Shape& shape) {
    int count = 0;
    for (TopExp_Explorer explorer{detail::ShapeAccess::occt(shape), TopAbs_SOLID}; explorer.More();
         explorer.Next()) {
        ++count;
    }
    return count;
}

/// The volume `gem` and `head` share: none if the kernel finds they only
/// touch (a rejected intersection).
double shared(const Gem& gem, const Shape& head) {
    const auto solid = make_gem(gem);
    if (!solid) {
        ADD_FAILURE() << solid.error().message.text();
        return 0.0;
    }
    const auto common = boolean_intersection(*solid, head);
    if (!common) {
        return 0.0;
    }
    return volume(*common).value_or(0.0);
}

void expect_one_head(Cut cut, double size) {
    const Gem gem = stone(cut, size);
    const ProngSpec spec = ProngSpec::standard(gem);
    const auto head = make_head(gem, spec, core::standard_gallery(spec), Interrupt::never());
    ASSERT_TRUE(head.has_value()) << head.error().message.text();
    EXPECT_TRUE(is_solids(*head));
    EXPECT_EQ(solids_in(*head), 1);
    EXPECT_GT(volume(*head).value_or(0.0), 0.0);
    EXPECT_LT(shared(gem, *head), kShared);
}

TEST(MakeHead, ARound15HeadIsOneSolidThatHugsTheStone) {
    expect_one_head(Cut::RoundBrilliant, 1.5);
}

TEST(MakeHead, APearHeadIsOneSolidThatHugsTheStone) { expect_one_head(Cut::Pear, 6.0); }

// A narrow stone's tight corners: a rail fitted through 24 points alone
// cut inside them and missed a corner prong, two solids.
TEST(MakeHead, ABaguettesHeadReachesEveryCornerProng) { expect_one_head(Cut::Baguette, 6.0); }

TEST(MakeHead, RefusesAGalleryThatDoesNotFitTheProngs) {
    const Gem gem = stone(Cut::RoundBrilliant, 1.5);
    const ProngSpec spec = ProngSpec::standard(gem);
    const auto head = make_head(
        gem, spec,
        {.height = Millimetres{spec.values().sink.value() + 1.0}, .wire = Millimetres{0.4}},
        Interrupt::never());
    ASSERT_FALSE(head.has_value());
    EXPECT_EQ(head.error().kind, GeometryErrorKind::InvalidArgument);
}

TEST(MakeHead, StopsWhenInterrupted) {
    std::stop_source source;
    source.request_stop();
    const Interrupt interrupt{source.get_token()};
    const Gem gem = stone(Cut::RoundBrilliant, 1.5);
    const ProngSpec spec = ProngSpec::standard(gem);
    const auto head = make_head(gem, spec, core::standard_gallery(spec), interrupt);
    ASSERT_FALSE(head.has_value());
    EXPECT_EQ(head.error().kind, GeometryErrorKind::Cancelled);
}

TEST(MakeHead, ReportsOnlyIntoItsCallersStage) {
    // The first of two heads: its progress stays in the first half, so
    // that a job of several never goes back.
    const Interrupt interrupt{std::stop_token{}};
    interrupt.stage(0, 2);
    const Gem gem = stone(Cut::RoundBrilliant, 1.5);
    const ProngSpec spec = ProngSpec::standard(gem);
    const auto head = make_head(gem, spec, core::standard_gallery(spec), interrupt);
    ASSERT_TRUE(head.has_value()) << head.error().message.text();
    EXPECT_LE(interrupt.fraction(), 0.5);
}

TEST(MakeProng, ARoundTipEndsInAHalfBallAtTheTip) {
    const core::ProngPlacement placement{.foot = {.x = 0.0, .y = 0.0, .z = 0.0},
                                         .seat = {.x = 0.0, .y = 0.0, .z = 1.0},
                                         .tip = {.x = 0.0, .y = 0.0, .z = 3.0},
                                         .axis = {.x = 0.0, .y = 0.0, .z = 1.0}};
    constexpr double kRadius = 0.5;
    const auto round = make_prong(placement, Millimetres{2.0 * kRadius}, core::ProngTip::Round);
    ASSERT_TRUE(round.has_value()) << round.error().message.text();
    // A cylinder 2.5 long and a half ball.
    const double cylinder = std::numbers::pi * kRadius * kRadius * 2.5;
    const double half_ball = 2.0 * std::numbers::pi * kRadius * kRadius * kRadius / 3.0;
    EXPECT_NEAR(volume(*round).value(), cylinder + half_ball, 1e-6);
    const auto flat = make_prong(placement, Millimetres{2.0 * kRadius}, core::ProngTip::Flat);
    ASSERT_TRUE(flat.has_value()) << flat.error().message.text();
    EXPECT_NEAR(volume(*flat).value(), std::numbers::pi * kRadius * kRadius * 3.0, 1e-6);
}

TEST(MakeProng, RefusesATipNoHigherThanTheWiresRadius) {
    const core::ProngPlacement placement{.foot = {.x = 0.0, .y = 0.0, .z = 0.0},
                                         .seat = {.x = 0.0, .y = 0.0, .z = 0.0},
                                         .tip = {.x = 0.0, .y = 0.0, .z = 0.3},
                                         .axis = {.x = 0.0, .y = 0.0, .z = 1.0}};
    const auto prong = make_prong(placement, Millimetres{0.8}, core::ProngTip::Round);
    ASSERT_FALSE(prong.has_value());
    EXPECT_EQ(prong.error().kind, GeometryErrorKind::InvalidArgument);
}

// A bead is one ball, centred on the point given, its axis the normal: a
// valid solid of the ball's volume, reaching its radius from the point
// every way. A normal with no length, a point not finite and a diameter of
// nothing are refused.
TEST(MakeBead, IsABallCentredOnThePoint) {
    constexpr double kRadius = 0.2;
    const core::Point3 at{.x = 1.0, .y = -2.0, .z = 3.0};
    const auto bead = make_bead(at, {.x = 0.0, .y = 1.0, .z = 1.0}, Millimetres{2.0 * kRadius});
    ASSERT_TRUE(bead.has_value()) << bead.error().message.text();
    EXPECT_EQ(solids_in(*bead), 1);
    EXPECT_NEAR(volume(*bead).value(), 4.0 * std::numbers::pi * kRadius * kRadius * kRadius / 3.0,
                1e-9);
    GProp_GProps properties;
    BRepGProp::VolumeProperties(detail::ShapeAccess::occt(*bead), properties);
    const gp_Pnt centre = properties.CentreOfMass();
    EXPECT_NEAR(centre.X(), at.x, 1e-9);
    EXPECT_NEAR(centre.Y(), at.y, 1e-9);
    EXPECT_NEAR(centre.Z(), at.z, 1e-9);

    for (const auto& refused :
         {make_bead(at, {.x = 0.0, .y = 0.0, .z = 0.0}, Millimetres{0.4}),
          make_bead({.x = std::numeric_limits<double>::quiet_NaN(), .y = 0.0, .z = 0.0},
                    {.x = 0.0, .y = 0.0, .z = 1.0}, Millimetres{0.4}),
          make_bead(at, {.x = 0.0, .y = 0.0, .z = 1.0}, Millimetres{0.0})}) {
        ASSERT_FALSE(refused.has_value());
        EXPECT_EQ(refused.error().kind, GeometryErrorKind::InvalidArgument);
    }
}

// Twelve beads round a hexagon of stones on the side of a 10 mm cylinder,
// as a pavé raises them, each centred on the surface: united with the
// cylinder, they make one valid solid. With each ball's poles on its
// normal, the curve it meets the surface on lay along its own equator, and
// the union of all twelve came out invalid.
TEST(MakeBead, BeadsOnACylinderUniteIntoOneSolid) {
    constexpr double kCylinderRadius = 10.0;
    constexpr double kPitch = 1.1673;
    constexpr double kDiameter = 0.4482;
    constexpr int kAround = 6;
    const auto cylinder =
        make_cylinder({.x = 0.0, .y = 0.0, .z = 0.0}, {.x = 0.0, .y = 0.0, .z = 1.0},
                      Millimetres{kCylinderRadius}, Millimetres{4.0});
    ASSERT_TRUE(cylinder.has_value()) << cylinder.error().message.text();
    std::vector<Shape> parts{*cylinder};
    // Between the middle stone and each two of the six about it, and
    // beyond each pair of the six, about (10, 0, 2).
    for (const double reach : {kPitch / std::numbers::sqrt3, 2.0 * kPitch / std::numbers::sqrt3}) {
        for (int index = 0; index < kAround; ++index) {
            const double turn = (std::numbers::pi / 6.0) + (index * std::numbers::pi / 3.0);
            const double across = reach * std::cos(turn);
            const double up = 2.0 + (reach * std::sin(turn));
            const double out = std::sqrt((kCylinderRadius * kCylinderRadius) - (across * across));
            const auto bead =
                make_bead({.x = out, .y = across, .z = up},
                          {.x = out / kCylinderRadius, .y = across / kCylinderRadius, .z = 0.0},
                          Millimetres{kDiameter});
            ASSERT_TRUE(bead.has_value()) << bead.error().message.text();
            parts.push_back(*bead);
        }
    }
    const auto united = boolean_union(parts);
    ASSERT_TRUE(united.has_value()) << united.error().message.text();
    EXPECT_EQ(solids_in(*united), 1);
}

TEST(MakeRail, ARoundOutlineMakesATorus) {
    core::Outline circle;
    constexpr int kPoints = 32;
    constexpr double kMajor = 2.0;
    constexpr double kMinor = 0.25;
    for (int index = 0; index < kPoints; ++index) {
        const double turn = 2.0 * std::numbers::pi * index / kPoints;
        circle.points.push_back({.x = kMajor * std::cos(turn), .y = kMajor * std::sin(turn)});
    }
    const auto rail = make_rail(circle, Frame::world(), Millimetres{2.0 * kMinor});
    ASSERT_TRUE(rail.has_value()) << rail.error().message.text();
    const double torus = 2.0 * std::numbers::pi * std::numbers::pi * kMajor * kMinor * kMinor;
    EXPECT_NEAR(volume(*rail).value(), torus, 1e-6 * torus);
}

TEST(MakeRail, RefusesTooFewPoints) {
    const core::Outline two{.points = {{.x = 0.0, .y = 0.0}, {.x = 1.0, .y = 0.0}}};
    const auto rail = make_rail(two, Frame::world(), Millimetres{0.5});
    ASSERT_FALSE(rail.has_value());
    EXPECT_EQ(rail.error().kind, GeometryErrorKind::InvalidArgument);
}

TEST(MakeHaloFrame, EightStonesAboutA15CentreGiveOneSolidClearOfEveryStone) {
    const Gem centre = stone(Cut::RoundBrilliant, 1.5);
    const core::HaloSpec halo = core::HaloSpec::standard(Millimetres{0.8}).value();
    const ProngSpec spec = ProngSpec::standard(stone(Cut::RoundBrilliant, 0.8));
    const auto layout = core::halo_stations(centre, halo, spec);
    ASSERT_TRUE(layout.has_value());
    ASSERT_EQ(layout->stones.size(), 8U);
    const auto frame = make_halo_frame(centre, halo, spec, Interrupt::never());
    ASSERT_TRUE(frame.has_value()) << frame.error().message.text();
    EXPECT_TRUE(is_solids(*frame));
    EXPECT_EQ(solids_in(*frame), 1);
    EXPECT_GT(volume(*frame).value_or(0.0), 0.0);
    EXPECT_LT(shared(centre, *frame), kShared);
    for (const Gem& halo_stone : layout->stones) {
        EXPECT_LT(shared(halo_stone, *frame), kShared);
    }
}

TEST(MakeHaloFrame, RefusesARingOfFewerThanThreeStones) {
    const Gem centre = stone(Cut::RoundBrilliant, 0.5);
    const core::HaloSpec halo = core::HaloSpec::make({.stone = Millimetres{5.0},
                                                      .centre_gap = Millimetres{0.0},
                                                      .stone_gap = Millimetres{0.0},
                                                      .depth = Millimetres{0.0}})
                                    .value();
    const ProngSpec spec = ProngSpec::standard(stone(Cut::RoundBrilliant, 5.0));
    const auto frame = make_halo_frame(centre, halo, spec, Interrupt::never());
    ASSERT_FALSE(frame.has_value());
    EXPECT_EQ(frame.error().kind, GeometryErrorKind::InvalidArgument);
}

TEST(MakeHaloFrame, SaysWhenStonesComeFurtherApartThanAProngSpans) {
    // 1 mm stones 0.8 mm apart about a 1.5 mm centre, on 0.6 mm prongs:
    // the layout is refused as too far apart, not as a place not finite.
    const Gem centre = stone(Cut::RoundBrilliant, 1.5);
    const core::HaloSpec halo = core::HaloSpec::make({.stone = Millimetres{1.0},
                                                      .centre_gap = Millimetres{0.8},
                                                      .stone_gap = Millimetres{0.8},
                                                      .depth = Millimetres{0.0}})
                                    .value();
    const auto frame = make_halo_frame(
        centre, halo, ProngSpec::standard(stone(Cut::RoundBrilliant, 1.0)), Interrupt::never());
    ASSERT_FALSE(frame.has_value());
    EXPECT_EQ(frame.error().kind, GeometryErrorKind::InvalidArgument);
    EXPECT_NE(frame.error().message.text().find("further apart"), std::string::npos)
        << frame.error().message.text();
}

TEST(MakeHaloFrame, StopsWhenInterrupted) {
    std::stop_source source;
    source.request_stop();
    const Interrupt interrupt{source.get_token()};
    const Gem centre = stone(Cut::RoundBrilliant, 1.5);
    const auto frame =
        make_halo_frame(centre, core::HaloSpec::standard(Millimetres{0.8}).value(),
                        ProngSpec::standard(stone(Cut::RoundBrilliant, 0.8)), interrupt);
    ASSERT_FALSE(frame.has_value());
    EXPECT_EQ(frame.error().kind, GeometryErrorKind::Cancelled);
}

}  // namespace
}  // namespace lilivy::geometry
