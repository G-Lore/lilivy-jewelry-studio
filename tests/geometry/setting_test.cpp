// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/setting.hpp"

#include <gtest/gtest.h>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>

#include <cmath>
#include <expected>
#include <numbers>
#include <stop_token>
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
        ADD_FAILURE() << solid.error().message;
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
    ASSERT_TRUE(head.has_value()) << head.error().message;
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
    ASSERT_TRUE(head.has_value()) << head.error().message;
    EXPECT_LE(interrupt.fraction(), 0.5);
}

TEST(MakeProng, ARoundTipEndsInAHalfBallAtTheTip) {
    const core::ProngPlacement placement{.foot = {.x = 0.0, .y = 0.0, .z = 0.0},
                                         .seat = {.x = 0.0, .y = 0.0, .z = 1.0},
                                         .tip = {.x = 0.0, .y = 0.0, .z = 3.0},
                                         .axis = {.x = 0.0, .y = 0.0, .z = 1.0}};
    constexpr double kRadius = 0.5;
    const auto round = make_prong(placement, Millimetres{2.0 * kRadius}, core::ProngTip::Round);
    ASSERT_TRUE(round.has_value()) << round.error().message;
    // A cylinder 2.5 long and a half ball.
    const double cylinder = std::numbers::pi * kRadius * kRadius * 2.5;
    const double half_ball = 2.0 * std::numbers::pi * kRadius * kRadius * kRadius / 3.0;
    EXPECT_NEAR(volume(*round).value(), cylinder + half_ball, 1e-6);
    const auto flat = make_prong(placement, Millimetres{2.0 * kRadius}, core::ProngTip::Flat);
    ASSERT_TRUE(flat.has_value()) << flat.error().message;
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
    ASSERT_TRUE(rail.has_value()) << rail.error().message;
    const double torus = 2.0 * std::numbers::pi * std::numbers::pi * kMajor * kMinor * kMinor;
    EXPECT_NEAR(volume(*rail).value(), torus, 1e-6 * torus);
}

TEST(MakeRail, RefusesTooFewPoints) {
    const core::Outline two{.points = {{.x = 0.0, .y = 0.0}, {.x = 1.0, .y = 0.0}}};
    const auto rail = make_rail(two, Frame::world(), Millimetres{0.5});
    ASSERT_FALSE(rail.has_value());
    EXPECT_EQ(rail.error().kind, GeometryErrorKind::InvalidArgument);
}

}  // namespace
}  // namespace lilivy::geometry
