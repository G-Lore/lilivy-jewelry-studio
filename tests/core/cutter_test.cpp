// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/cutter.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <ranges>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-9;
constexpr double kStoneSize = 6.0;
constexpr int kDomeSamples = 24;
constexpr int kEdgeSamples = 16;

Gem stone(Cut cut, const Frame& frame = Frame::world()) {
    return Gem::make(cut, GemSize::diameter(Millimetres{kStoneSize}).value(), GemMaterial::Diamond,
                     frame)
        .value();
}

/// A spec as tight as the ranges allow: the least clearances, no seat, the
/// least top, the widest and shallowest hole.
CutterSpec tightest() {
    return CutterSpec::make({.girdle_clearance = Millimetres{CutterSpec::kGirdleClearanceMinimum},
                             .seat_height = Millimetres{0.0},
                             .top_extension = Millimetres{CutterSpec::kTopExtensionMinimum},
                             .pavilion_clearance = Millimetres{0.0},
                             .hole_diameter = CutterSpec::kHoleDiameterMaximum,
                             .hole_depth = Millimetres{CutterSpec::kHoleDepthMinimum}})
        .value();
}

/// A spec with the narrowest hole and the widest pavilion clearance.
CutterSpec loosest() {
    return CutterSpec::make(
               {.girdle_clearance = Millimetres{CutterSpec::kGirdleClearanceMaximum},
                .seat_height = Millimetres{CutterSpec::kSeatHeightMaximum},
                .top_extension = Millimetres{1.0},
                .pavilion_clearance = Millimetres{CutterSpec::kPavilionClearanceMaximum},
                .hole_diameter = CutterSpec::kHoleDiameterMinimum,
                .hole_depth = Millimetres{2.0}})
        .value();
}

/// The points that bound `gem` in its own frame: its facets' corners, or a
/// cabochon's dome sampled round its base and up to its top.
std::vector<Point3> local_points(const Gem& gem) {
    std::vector<Point3> points;
    if (const std::optional<Dome> cap = dome(gem)) {
        for (int at = 0; at < kDomeSamples; ++at) {
            const double angle = 2.0 * std::numbers::pi * at / kDomeSamples;
            points.push_back({.x = cap->length / 2.0 * std::cos(angle),
                              .y = cap->width / 2.0 * std::sin(angle),
                              .z = 0.0});
        }
        points.push_back({.x = 0.0, .y = 0.0, .z = cap->height});
        return points;
    }
    const Frame& frame = gem.frame();
    for (const Point3& point : facets(gem).positions) {
        const double dx = point.x - frame.origin().x;
        const double dy = point.y - frame.origin().y;
        const double dz = point.z - frame.origin().z;
        const auto along = [&](const Vector3& axis) {
            return (dx * axis.x) + (dy * axis.y) + (dz * axis.z);
        };
        points.push_back({.x = along(frame.x()), .y = along(frame.y()), .z = along(frame.z())});
    }
    return points;
}

/// Points along every edge of `gem`'s facets, in its own frame, corners
/// included: a cutter that is not convex can hold two corners and not the
/// edge between them. A cabochon's bounding points (`local_points`).
std::vector<Point3> edge_points(const Gem& gem) {
    const std::vector<Point3> corners = local_points(gem);
    if (dome(gem)) {
        return corners;
    }
    std::vector<Point3> points;
    for (const std::vector<std::uint32_t>& face : facets(gem).faces) {
        for (std::size_t at = 0; at < face.size(); ++at) {
            const Point3& from = corners.at(face.at(at));
            const Point3& to = corners.at(face.at((at + 1) % face.size()));
            for (int step = 0; step < kEdgeSamples; ++step) {
                const double share = static_cast<double>(step) / kEdgeSamples;
                points.push_back({.x = from.x + (share * (to.x - from.x)),
                                  .y = from.y + (share * (to.y - from.y)),
                                  .z = from.z + (share * (to.z - from.z))});
            }
        }
    }
    return points;
}

/// The profile's outside, from its top corner to its bottom corner, and
/// whether `point` (radius, z) is within it: no further from the axis than
/// the outside is at its height, and between its top and bottom.
bool profile_holds(const CutterProfile& profile, double radius, double z) {
    const std::vector<ProfilePoint>& points = profile.points;
    if (z > points.front().z + kTolerance || z < points.back().z - kTolerance) {
        return false;
    }
    double reach = 0.0;
    for (std::size_t at = 1; at + 2 < points.size(); ++at) {
        const ProfilePoint& upper = points.at(at);
        const ProfilePoint& lower = points.at(at + 1);
        if (z <= upper.z && z >= lower.z && upper.z > lower.z) {
            const double share = (upper.z - z) / (upper.z - lower.z);
            reach = std::max(reach, upper.radius + (share * (lower.radius - upper.radius)));
        }
    }
    return radius <= reach + kTolerance;
}

/// How far `point` (radius, z) is, square to it, from the line of a round
/// brilliant's sloping wall (the profile's fourth and third points from the
/// end, where the slope meets the straight wall and the hole), carried on
/// down past the hole: the slope holds the stone as if it ran on.
double slope_gap(const CutterProfile& profile, double radius, double z) {
    const ProfilePoint& from = profile.points.at(profile.points.size() - 4);
    const ProfilePoint& to = profile.points.at(profile.points.size() - 3);
    const double along_r = to.radius - from.radius;
    const double along_z = to.z - from.z;
    return std::abs(((radius - from.radius) * along_z) - ((z - from.z) * along_r)) /
           std::hypot(along_r, along_z);
}

/// Whether `point` is inside `polygon`: by its winding number about it.
bool encloses(const std::vector<Point2>& polygon, const Point2& point) {
    int winding = 0;
    for (std::size_t at = 0; at < polygon.size(); ++at) {
        const Point2& from = polygon.at(at);
        const Point2& to = polygon.at((at + 1) % polygon.size());
        const double side =
            ((to.x - from.x) * (point.y - from.y)) - ((point.x - from.x) * (to.y - from.y));
        if (from.y <= point.y && to.y > point.y && side > 0.0) {
            ++winding;
        } else if (from.y > point.y && to.y <= point.y && side < 0.0) {
            --winding;
        }
    }
    return winding != 0;
}

/// Whether the cutter the sections make holds `point`: between its top and
/// bottom, and inside the section there, each point of it the same share of
/// the way between the same points of the sections above and below.
bool sections_hold(const std::vector<CutterSection>& sections, const Point3& point) {
    for (std::size_t at = 0; at + 1 < sections.size(); ++at) {
        const CutterSection& upper = sections.at(at);
        const CutterSection& lower = sections.at(at + 1);
        if (point.z <= upper.z && point.z >= lower.z && upper.z > lower.z) {
            const double share = (upper.z - point.z) / (upper.z - lower.z);
            std::vector<Point2> section;
            for (std::size_t index = 0; index < upper.outline.points.size(); ++index) {
                const Point2& from = upper.outline.points.at(index);
                const Point2& to = lower.outline.points.at(index);
                section.push_back({.x = from.x + (share * (to.x - from.x)),
                                   .y = from.y + (share * (to.y - from.y))});
            }
            // A point the slope holds with no clearance is on it, give or
            // take a rounding: drawn in toward the axis by `kTolerance`.
            const double length = std::hypot(point.x, point.y);
            const double inward = length > kTolerance ? (length - kTolerance) / length : 0.0;
            if (encloses(section, {.x = point.x * inward, .y = point.y * inward})) {
                return true;
            }
        }
    }
    return false;
}

Point3 minus(const Point3& lhs, const Point3& rhs) {
    return {.x = lhs.x - rhs.x, .y = lhs.y - rhs.y, .z = lhs.z - rhs.z};
}

double dot(const Point3& lhs, const Point3& rhs) {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

/// How far `point` is from the triangle `a`, `b`, `c`: from its nearest
/// point, inside, on an edge or a corner (Ericson, Real-Time Collision
/// Detection, 5.1.5).
double triangle_distance(const Point3& point, const Point3& a, const Point3& b, const Point3& c) {
    const Point3 ab = minus(b, a);
    const Point3 ac = minus(c, a);
    const Point3 ap = minus(point, a);
    const auto from = [&point](const Point3& origin, const Point3& along, double share) {
        return std::hypot(point.x - (origin.x + (share * along.x)),
                          point.y - (origin.y + (share * along.y)),
                          point.z - (origin.z + (share * along.z)));
    };
    const double d1 = dot(ab, ap);
    const double d2 = dot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) {
        return from(a, ab, 0.0);
    }
    const Point3 bp = minus(point, b);
    const double d3 = dot(ab, bp);
    const double d4 = dot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) {
        return from(b, ab, 0.0);
    }
    const double vc = (d1 * d4) - (d3 * d2);
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        return from(a, ab, d1 / (d1 - d3));
    }
    const Point3 cp = minus(point, c);
    const double d5 = dot(ab, cp);
    const double d6 = dot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) {
        return from(c, ab, 0.0);
    }
    const double vb = (d5 * d2) - (d1 * d6);
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        return from(a, ac, d2 / (d2 - d6));
    }
    const double va = (d3 * d6) - (d5 * d4);
    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
        return from(b, minus(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6)));
    }
    const double denominator = 1.0 / (va + vb + vc);
    const double v = vb * denominator;
    const double w = vc * denominator;
    return std::hypot(point.x - (a.x + (ab.x * v) + (ac.x * w)),
                      point.y - (a.y + (ab.y * v) + (ac.y * w)),
                      point.z - (a.z + (ab.z * v) + (ac.z * w)));
}

/// The nearest any point of `gem`'s pavilion, its edges sampled, comes to
/// the sloping wall of its cutter's `sections`: the flat faces between the
/// section where the wall starts to slope and the one where it has
/// narrowed into the hole, each cut into two triangles.
double nearest_slope_gap(const Gem& gem, const std::vector<CutterSection>& sections) {
    const CutterSection& upper = sections.at(sections.size() - 3);
    const CutterSection& lower = sections.at(sections.size() - 2);
    const double girdle_bottom = sections.at(1).z;
    const std::size_t count = upper.outline.points.size();
    const auto at = [](const CutterSection& section, std::size_t index) {
        const Point2& point = section.outline.points.at(index);
        return Point3{.x = point.x, .y = point.y, .z = section.z};
    };
    double nearest = std::numeric_limits<double>::infinity();
    for (const Point3& point : edge_points(gem)) {
        if (point.z > girdle_bottom + kTolerance) {
            continue;
        }
        for (std::size_t index = 0; index < count; ++index) {
            const std::size_t next = (index + 1) % count;
            nearest = std::min(
                {nearest,
                 triangle_distance(point, at(upper, index), at(upper, next), at(lower, next)),
                 triangle_distance(point, at(upper, index), at(lower, next), at(lower, index))});
        }
    }
    return nearest;
}

/// Whether `gem`'s cutter made to `spec` holds every point that bounds it.
void expect_cutter_holds(const Gem& gem, const CutterSpec& spec) {
    const std::vector<Point3> points = edge_points(gem);
    if (const auto profile = cutter_profile(gem, spec)) {
        ASSERT_FALSE(cutter_sections(gem, spec).has_value());
        const double stretch = gem.size().width().value() / gem.size().length().value();
        for (const Point3& point : points) {
            EXPECT_TRUE(profile_holds(*profile, std::hypot(point.x * stretch, point.y), point.z))
                << "cut " << facts(gem.cut()).key << " at " << point.x << ", " << point.y << ", "
                << point.z;
        }
        return;
    }
    const auto sections = cutter_sections(gem, spec);
    ASSERT_TRUE(sections.has_value());
    for (const Point3& point : points) {
        EXPECT_TRUE(sections_hold(*sections, point))
            << "cut " << facts(gem.cut()).key << " at " << point.x << ", " << point.y << ", "
            << point.z;
    }
}

TEST(CutterSpec, StandardIsTheProjectsChoice) {
    const CutterValues values = CutterSpec::standard().values();
    EXPECT_DOUBLE_EQ(values.girdle_clearance.value(), 0.05);
    EXPECT_DOUBLE_EQ(values.seat_height.value(), 0.3);
    EXPECT_DOUBLE_EQ(values.top_extension.value(), 2.0);
    EXPECT_DOUBLE_EQ(values.pavilion_clearance.value(), 0.05);
    EXPECT_DOUBLE_EQ(values.hole_diameter, 0.5);
    EXPECT_DOUBLE_EQ(values.hole_depth.value(), 1.0);
    // The standard values are within the ranges `make` holds them to.
    EXPECT_TRUE(CutterSpec::make(values).has_value());
}

TEST(CutterSpec, TakesEveryBound) {
    EXPECT_TRUE(CutterSpec::make(tightest().values()).has_value());
    EXPECT_TRUE(CutterSpec::make(loosest().values()).has_value());
    CutterValues values = CutterSpec::standard().values();
    values.top_extension = Millimetres{CutterSpec::kTopExtensionMaximum};
    values.hole_depth = Millimetres{CutterSpec::kHoleDepthMaximum};
    EXPECT_TRUE(CutterSpec::make(values).has_value());
}

TEST(CutterSpec, RefusesEachValueOutsideItsRange) {
    const CutterValues standard = CutterSpec::standard().values();
    const double nudge = 1e-9;
    std::vector<CutterValues> refused;
    const auto with = [&](auto change) {
        CutterValues values = standard;
        change(values);
        refused.push_back(values);
    };
    with([&](CutterValues& v) {
        v.girdle_clearance = Millimetres{CutterSpec::kGirdleClearanceMinimum - nudge};
    });
    with([&](CutterValues& v) {
        v.girdle_clearance = Millimetres{CutterSpec::kGirdleClearanceMaximum + nudge};
    });
    with([&](CutterValues& v) { v.seat_height = Millimetres{-nudge}; });
    with([&](CutterValues& v) {
        v.seat_height = Millimetres{CutterSpec::kSeatHeightMaximum + nudge};
    });
    with([&](CutterValues& v) {
        v.top_extension = Millimetres{CutterSpec::kTopExtensionMinimum - nudge};
    });
    with([&](CutterValues& v) {
        v.top_extension = Millimetres{CutterSpec::kTopExtensionMaximum + nudge};
    });
    with([&](CutterValues& v) { v.pavilion_clearance = Millimetres{-nudge}; });
    with([&](CutterValues& v) {
        v.pavilion_clearance = Millimetres{CutterSpec::kPavilionClearanceMaximum + nudge};
    });
    with([&](CutterValues& v) { v.hole_diameter = CutterSpec::kHoleDiameterMinimum - nudge; });
    with([&](CutterValues& v) { v.hole_diameter = CutterSpec::kHoleDiameterMaximum + nudge; });
    with([&](CutterValues& v) {
        v.hole_depth = Millimetres{CutterSpec::kHoleDepthMinimum - nudge};
    });
    with([&](CutterValues& v) {
        v.hole_depth = Millimetres{CutterSpec::kHoleDepthMaximum + nudge};
    });
    for (const CutterValues& values : refused) {
        const auto made = CutterSpec::make(values);
        ASSERT_FALSE(made.has_value());
        EXPECT_EQ(made.error(), CutterError::OutOfRange);
    }
}

TEST(CutterSpec, RefusesANumberThatIsNotFinite) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinite = std::numeric_limits<double>::infinity();
    for (const double bad : {nan, infinite}) {
        CutterValues values = CutterSpec::standard().values();
        values.hole_diameter = bad;
        EXPECT_EQ(CutterSpec::make(values).error(), CutterError::NotFinite);
        values = CutterSpec::standard().values();
        values.seat_height = Millimetres{bad};
        EXPECT_EQ(CutterSpec::make(values).error(), CutterError::NotFinite);
    }
}

// A round brilliant's cutter turns about its axis: from the axis at the
// top, a straight wall the clearance outside the girdle's corners, a slope
// at the pavilion's angle into the hole, half the stone's width across,
// and back to the axis at the hole's bottom, a millimetre below the culet.
TEST(CutterProfile, RoundBrilliantIsAWallASlopeAndAHole) {
    const Gem gem = stone(Cut::RoundBrilliant);
    const CutterSpec spec = CutterSpec::standard();
    const auto profile = cutter_profile(gem, spec);
    ASSERT_TRUE(profile.has_value());
    const std::vector<ProfilePoint>& points = profile->points;
    ASSERT_GE(points.size(), 6U);
    EXPECT_EQ(points.front().radius, 0.0);
    EXPECT_EQ(points.back().radius, 0.0);

    const std::vector<Point3> corners = local_points(gem);
    const double stone_top = std::ranges::max(corners, {}, &Point3::z).z;
    const double culet = std::ranges::min(corners, {}, &Point3::z).z;
    EXPECT_NEAR(points.front().z, stone_top + 2.0, kTolerance);
    // The girdle's facets reach past its circle by 1 / cos(π / 64).
    const double corner = kStoneSize / 2.0 / std::cos(std::numbers::pi / 64.0);
    EXPECT_NEAR(points.at(1).radius, corner + 0.05, kTolerance);
    EXPECT_NEAR(points.at(2).z, -gem.girdle_thickness().value() / 2.0, kTolerance);
    const ProfilePoint& narrowed = points.at(points.size() - 3);
    EXPECT_NEAR(narrowed.radius, kStoneSize / 4.0, kTolerance);
    EXPECT_NEAR(points.at(points.size() - 2).radius, kStoneSize / 4.0, kTolerance);
    EXPECT_NEAR(points.back().z, std::min(culet, narrowed.z) - 1.0, kTolerance);
    // The slope is at the pavilion's angle.
    const ProfilePoint& slope_top = points.at(points.size() - 4);
    const double angle = std::atan2(slope_top.z - narrowed.z, slope_top.radius - narrowed.radius);
    EXPECT_NEAR(angle * 180.0 / std::numbers::pi, gem.proportions().values().pavilion_angle.value(),
                1e-9);
}

// The pavilion, its corners on the girdle's bottom among them, is cleared
// by the pavilion clearance, square to the sloping wall, where it comes
// nearest: no nearer, and no further. (With none, the girdle clearance
// keeps the girdle's corners off it: `HoldsEveryCutWhateverTheSpec`.)
TEST(CutterProfile, ClearsThePavilionByItsClearance) {
    const Gem gem = stone(Cut::RoundBrilliant);
    for (const double clearance : {0.05, 0.5}) {
        CutterValues values = CutterSpec::standard().values();
        values.pavilion_clearance = Millimetres{clearance};
        const auto profile = cutter_profile(gem, CutterSpec::make(values).value());
        ASSERT_TRUE(profile.has_value());
        double nearest = std::numeric_limits<double>::infinity();
        const double girdle_bottom = -gem.girdle_thickness().value() / 2.0;
        for (const Point3& corner : local_points(gem)) {
            if (corner.z <= girdle_bottom + 1e-9) {
                nearest = std::min(nearest,
                                   slope_gap(*profile, std::hypot(corner.x, corner.y), corner.z));
            }
        }
        EXPECT_NEAR(nearest, clearance, 1e-9) << "clearance " << clearance;
    }
}

TEST(CutterProfile, CabochonHasAFloorUnderItsBase) {
    const Gem gem = stone(Cut::RoundCabochon);
    const auto profile = cutter_profile(gem, CutterSpec::standard());
    ASSERT_TRUE(profile.has_value());
    const Dome cap = dome(gem).value();
    const std::vector<ProfilePoint>& points = profile->points;
    ASSERT_EQ(points.size(), 6U);
    EXPECT_NEAR(points.at(0).z, cap.height + 2.0, kTolerance);
    EXPECT_NEAR(points.at(1).radius, (kStoneSize / 2.0) + 0.05, kTolerance);
    EXPECT_NEAR(points.at(2).z, -0.05, kTolerance);
    EXPECT_NEAR(points.at(3).radius, kStoneSize / 4.0, kTolerance);
    EXPECT_NEAR(points.at(4).z, -1.05, kTolerance);
}

// A low stone under a high seat: the top is above the seat, not the stone.
TEST(CutterProfile, TopRisesAboveTheSeatWhereItIsHigher) {
    const Gem gem = stone(Cut::RoundBrilliant);
    CutterValues values = CutterSpec::standard().values();
    values.seat_height = Millimetres{5.0};
    const auto profile = cutter_profile(gem, CutterSpec::make(values).value());
    ASSERT_TRUE(profile.has_value());
    EXPECT_NEAR(profile->points.front().z, (gem.girdle_thickness().value() / 2.0) + 5.0 + 2.0,
                kTolerance);
}

TEST(CutterProfile, OnlyTurnedCutsHaveOne) {
    for (const CutFacts& each : kCuts) {
        const Gem gem = stone(each.cut);
        const bool turned =
            each.cut == Cut::RoundBrilliant || family(each.cut) == CutFamily::Cabochon;
        EXPECT_EQ(cutter_profile(gem, CutterSpec::standard()).has_value(), turned) << each.key;
        EXPECT_EQ(cutter_sections(gem, CutterSpec::standard()).has_value(), !turned) << each.key;
    }
}

// Every section has as many points as the others; the top two are the
// girdle's outline moved out by the clearance, the bottom two the hole,
// half the stone's width across.
TEST(CutterSections, MatchPointForPoint) {
    for (const Cut cut : {Cut::Oval, Cut::Pear, Cut::Marquise, Cut::Cushion, Cut::Heart,
                          Cut::Emerald, Cut::Asscher, Cut::Baguette, Cut::Princess}) {
        const Gem gem = stone(cut);
        const auto sections = cutter_sections(gem, CutterSpec::standard());
        ASSERT_TRUE(sections.has_value());
        ASSERT_GE(sections->size(), 4U);
        const std::size_t count = girdle_outline(gem).points.size();
        double above = std::numeric_limits<double>::infinity();
        for (const CutterSection& section : *sections) {
            EXPECT_EQ(section.outline.points.size(), count) << facts(cut).key;
            EXPECT_LT(section.z, above) << facts(cut).key;
            above = section.z;
        }
        const auto width_of = [](const CutterSection& section) {
            const auto ys = section.outline.points | std::views::transform(&Point2::y);
            return std::ranges::max(ys) - std::ranges::min(ys);
        };
        EXPECT_GT(width_of(sections->front()), gem.size().width().value() + 0.1 - 1e-9)
            << facts(cut).key;
        EXPECT_NEAR(width_of(sections->back()), gem.size().width().value() / 2.0, 1e-9)
            << facts(cut).key;
    }
}

// The step cuts' sides are straight: moved out by the clearance, a
// baguette's outline is 0.1 mm longer and wider.
TEST(CutterSections, MoveTheGirdleOutByTheClearance) {
    const Gem gem = stone(Cut::Baguette);
    const auto sections = cutter_sections(gem, CutterSpec::standard());
    ASSERT_TRUE(sections.has_value());
    const auto xs = sections->front().outline.points | std::views::transform(&Point2::x);
    EXPECT_NEAR(std::ranges::max(xs) - std::ranges::min(xs), kStoneSize + 0.1, 1e-9);
}

/// How far `point` is from the side from `from` to `to`.
double side_distance(const Point2& point, const Point2& from, const Point2& to) {
    const double dx = to.x - from.x;
    const double dy = to.y - from.y;
    const double share = std::clamp(
        (((point.x - from.x) * dx) + ((point.y - from.y) * dy)) / ((dx * dx) + (dy * dy)), 0.0,
        1.0);
    return std::hypot(point.x - (from.x + (share * dx)), point.y - (from.y + (share * dy)));
}

/// Whether the sides from `a` to `b` and from `c` to `d` cross.
bool sides_cross(const Point2& a, const Point2& b, const Point2& c, const Point2& d) {
    const auto side = [](const Point2& from, const Point2& to, const Point2& point) {
        return ((to.x - from.x) * (point.y - from.y)) - ((to.y - from.y) * (point.x - from.x));
    };
    return side(a, b, c) * side(a, b, d) < 0.0 && side(c, d, a) * side(c, d, b) < 0.0;
}

/// That no two sides of `outline` cross.
void expect_simple(const std::vector<Point2>& outline) {
    const std::size_t count = outline.size();
    for (std::size_t one = 0; one < count; ++one) {
        for (std::size_t two = one + 2; two < count; ++two) {
            EXPECT_FALSE(sides_cross(outline[one], outline[one + 1], outline[two],
                                     outline[(two + 1) % count]))
                << "sides " << one << " and " << two;
        }
    }
}

// #221: a heart's wall crosses itself at no size, and clears the girdle by
// the clearance: in the cleft of a small one the clearance is more than the
// short sides there are long, and moved out they crossed.
TEST(CutterSections, AMeleeHeartsWallDoesNotCrossItself) {
    for (const CutterSpec& spec : {CutterSpec::standard(), loosest()}) {
        const double clearance = spec.values().girdle_clearance.value();
        for (const double size : {0.5, 1.0, 1.9, 2.4}) {
            SCOPED_TRACE(size);
            const Gem gem = Gem::make(Cut::Heart, GemSize::diameter(Millimetres{size}).value(),
                                      GemMaterial::Diamond, Frame::world())
                                .value();
            const auto sections = cutter_sections(gem, spec);
            ASSERT_TRUE(sections.has_value());
            const std::vector<Point2>& wall = sections->front().outline.points;
            expect_simple(wall);
            for (const Point2& point : girdle_outline(gem).points) {
                double nearest = std::numeric_limits<double>::infinity();
                for (std::size_t at = 0; at < wall.size(); ++at) {
                    nearest = std::min(
                        nearest, side_distance(point, wall[at], wall[(at + 1) % wall.size()]));
                }
                EXPECT_GE(nearest, clearance - 1e-6);
            }
        }
    }
}

// The stone is inside its cutter, every cut, whatever the spec: each
// corner of its facets (a cabochon's dome, sampled) is inside the cutter's
// profile or between its sections.
TEST(Cutter, HoldsEveryCutWhateverTheSpec) {
    for (const CutterSpec& spec : {CutterSpec::standard(), tightest(), loosest()}) {
        for (const CutFacts& each : kCuts) {
            expect_cutter_holds(stone(each.cut), spec);
        }
    }
}

// Square to the sloping wall, every cut made from sections clears its
// pavilion by the pavilion clearance at least, wherever it comes nearest:
// a heart's cleft too, whose faces slope steeper than across the width
// (#110: 0.970 mm of 1 mm there).
TEST(CutterSections, ClearThePavilionByItsClearanceSquareToTheWall) {
    for (const double clearance : {0.05, 1.0}) {
        CutterValues values = CutterSpec::standard().values();
        values.girdle_clearance = Millimetres{clearance};
        values.pavilion_clearance = Millimetres{clearance};
        const CutterSpec spec = CutterSpec::make(values).value();
        for (const Cut cut : {Cut::Heart, Cut::Oval, Cut::Pear, Cut::Marquise, Cut::Cushion,
                              Cut::Emerald, Cut::Asscher, Cut::Baguette, Cut::Princess}) {
            const Gem gem = stone(cut);
            const auto sections = cutter_sections(gem, spec);
            ASSERT_TRUE(sections.has_value());
            EXPECT_GE(nearest_slope_gap(gem, *sections), clearance - 1e-6)
                << facts(cut).key << " clearance " << clearance;
        }
    }
}

// A pavilion clearance of the girdle clearance times the sine of the
// pavilion's angle leaves the slope's lag at nothing give or take a
// rounding: no section, nor profile point, so close under another that a
// wall between them would be a sliver.
TEST(Cutter, LeavesNoSliverUnderTheGirdle) {
    constexpr double kGirdle = 0.05;
    constexpr double kSliver = 1e-5;
    for (const CutFacts& each : kCuts) {
        const Gem gem = stone(each.cut);
        const double angle =
            gem.proportions().values().pavilion_angle.value() * std::numbers::pi / 180.0;
        CutterValues values = CutterSpec::standard().values();
        values.girdle_clearance = Millimetres{kGirdle};
        values.pavilion_clearance = Millimetres{kGirdle * std::sin(angle)};
        const CutterSpec spec = CutterSpec::make(values).value();
        std::vector<double> heights;
        if (const auto profile = cutter_profile(gem, spec)) {
            std::ranges::transform(profile->points, std::back_inserter(heights), &ProfilePoint::z);
        } else {
            const auto sections = cutter_sections(gem, spec).value();
            std::ranges::transform(sections, std::back_inserter(heights), &CutterSection::z);
        }
        for (std::size_t at = 0; at + 1 < heights.size(); ++at) {
            const double gap = std::abs(heights.at(at) - heights.at(at + 1));
            EXPECT_TRUE(gap == 0.0 || gap > kSliver) << each.key << " gap " << gap;
        }
    }
}

// Below where its slope narrows into the hole, a cutter is not convex: a
// stone whose deepest corners fit in the hole can still cross its rim
// between them and a corner above. Every hole the range allows, on a small
// stone and a large one, with no pavilion clearance to hide it.
TEST(Cutter, HoldsTheStonesEdgesAtEveryHole) {
    for (const double size : {kStoneSize, 30.0}) {
        for (int step = 0; step <= 8; ++step) {
            const CutterSpec spec =
                CutterSpec::make(
                    {.girdle_clearance = Millimetres{CutterSpec::kGirdleClearanceMinimum},
                     .seat_height = Millimetres{0.0},
                     .top_extension = Millimetres{1.0},
                     .pavilion_clearance = Millimetres{0.0},
                     .hole_diameter = CutterSpec::kHoleDiameterMinimum + (0.1 * step),
                     .hole_depth = Millimetres{1.0}})
                    .value();
            for (const CutFacts& each : kCuts) {
                const Gem gem = Gem::make(each.cut, GemSize::diameter(Millimetres{size}).value(),
                                          GemMaterial::Diamond, Frame::world())
                                    .value();
                expect_cutter_holds(gem, spec);
            }
        }
    }
}

// The profile and the sections are in the stone's own frame, wherever it
// sits.
TEST(Cutter, IsInTheStonesOwnFrame) {
    const Frame tilted = Frame::make({.x = 5.0, .y = -2.0, .z = 7.0},
                                     {.x = 1.0, .y = 1.0, .z = 1.0}, {.x = 1.0, .y = 0.0, .z = 0.0})
                             .value();
    for (const Cut cut : {Cut::RoundBrilliant, Cut::Emerald}) {
        const Gem placed = stone(cut, tilted);
        const Gem at_world = stone(cut);
        expect_cutter_holds(placed, CutterSpec::standard());
        if (const auto profile = cutter_profile(placed, CutterSpec::standard())) {
            const auto reference = cutter_profile(at_world, CutterSpec::standard()).value();
            ASSERT_EQ(profile->points.size(), reference.points.size());
            for (std::size_t at = 0; at < reference.points.size(); ++at) {
                EXPECT_NEAR(profile->points.at(at).z, reference.points.at(at).z, 1e-9);
            }
        } else {
            const auto sections = cutter_sections(placed, CutterSpec::standard()).value();
            const auto reference = cutter_sections(at_world, CutterSpec::standard()).value();
            ASSERT_EQ(sections.size(), reference.size());
            for (std::size_t at = 0; at < reference.size(); ++at) {
                EXPECT_NEAR(sections.at(at).z, reference.at(at).z, 1e-9);
            }
        }
    }
}

}  // namespace
}  // namespace lilivy::core
