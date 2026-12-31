// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/cutter.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <numbers>
#include <optional>
#include <vector>

#include "lilivy/core/cutter.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/display.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/gem.hpp"
#include "lilivy/geometry/shape.hpp"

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

}  // namespace
}  // namespace lilivy::geometry
