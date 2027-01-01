// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/facets.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr double kTolerance = 1e-9;
/// Facets of a round brilliant, girdle aside: 33 on the crown, 24 on the
/// pavilion.
constexpr std::size_t kBrilliantFacets = 57;
constexpr std::size_t kGirdleFacets = 64;

Gem round(double millimetres, GemMaterial material = GemMaterial::Diamond,
          const Frame& frame = Frame::world()) {
    return Gem::make(Cut::RoundBrilliant, GemSize::diameter(Millimetres{millimetres}).value(),
                     material, frame)
        .value();
}

Gem round_with(double millimetres, const ProportionValues& values) {
    return Gem::make(Cut::RoundBrilliant, GemSize::diameter(Millimetres{millimetres}).value(),
                     GemMaterial::Diamond, Frame::world(), Proportions::make(values).value())
        .value();
}

ProportionValues standard_values() { return standard_proportions(Cut::RoundBrilliant).values(); }

struct Normal {
    double x;
    double y;
    double z;
};

/// A face's unit normal, by Newell's method, and the mean of its corners.
std::pair<Normal, Point3> plane_of(const Polyhedron& polyhedron,
                                   const std::vector<std::uint32_t>& face) {
    Normal sum{.x = 0.0, .y = 0.0, .z = 0.0};
    Point3 centre{.x = 0.0, .y = 0.0, .z = 0.0};
    for (std::size_t index = 0; index < face.size(); ++index) {
        const Point3& from = polyhedron.positions.at(face.at(index));
        const Point3& to = polyhedron.positions.at(face.at((index + 1) % face.size()));
        sum.x += (from.y - to.y) * (from.z + to.z);
        sum.y += (from.z - to.z) * (from.x + to.x);
        sum.z += (from.x - to.x) * (from.y + to.y);
        centre.x += from.x;
        centre.y += from.y;
        centre.z += from.z;
    }
    const double length = std::hypot(sum.x, sum.y, sum.z);
    const auto count = static_cast<double>(face.size());
    return {Normal{.x = sum.x / length, .y = sum.y / length, .z = sum.z / length},
            Point3{.x = centre.x / count, .y = centre.y / count, .z = centre.z / count}};
}

double signed_distance(const Normal& normal, const Point3& centre, const Point3& point) {
    return (normal.x * (point.x - centre.x)) + (normal.y * (point.y - centre.y)) +
           (normal.z * (point.z - centre.z));
}

/// Every face lies in one plane, within `kTolerance` of the diameter.
void expect_planar(const Polyhedron& polyhedron, double diameter) {
    for (const auto& face : polyhedron.faces) {
        const auto [normal, centre] = plane_of(polyhedron, face);
        for (const std::uint32_t corner : face) {
            EXPECT_LE(std::abs(signed_distance(normal, centre, polyhedron.positions.at(corner))),
                      kTolerance * diameter);
        }
    }
}

/// Every position lies on the inner side of every face's plane.
void expect_convex(const Polyhedron& polyhedron, double diameter) {
    for (const auto& face : polyhedron.faces) {
        const auto [normal, centre] = plane_of(polyhedron, face);
        for (const Point3& point : polyhedron.positions) {
            EXPECT_LE(signed_distance(normal, centre, point), kTolerance * diameter);
        }
    }
}

/// Closed and consistently wound: every directed edge once, its reverse
/// once, and V − E + F = 2.
void expect_closed(const Polyhedron& polyhedron) {
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> directed;
    for (const auto& face : polyhedron.faces) {
        ASSERT_GE(face.size(), 3U);
        for (std::size_t index = 0; index < face.size(); ++index) {
            ++directed[{face.at(index), face.at((index + 1) % face.size())}];
        }
    }
    for (const auto& [edge, count] : directed) {
        EXPECT_EQ(count, 1);
        const auto reverse = directed.find({edge.second, edge.first});
        ASSERT_NE(reverse, directed.end());
        EXPECT_EQ(reverse->second, 1);
    }
    const auto vertices = static_cast<long>(polyhedron.positions.size());
    const auto edges = static_cast<long>(directed.size() / 2);
    const auto faces = static_cast<long>(polyhedron.faces.size());
    EXPECT_EQ(vertices - edges + faces, 2);
}

/// The angle, in degrees, of the face whose outward normal leans along +x
/// (no y part), upward if `up`, and that holds the highest (or lowest)
/// position: the bezel, or the main, at azimuth 0.
std::optional<double> facet_angle_at_zero(const Polyhedron& polyhedron, bool up) {
    const auto extreme = std::ranges::minmax(polyhedron.positions, {}, &Point3::z);
    const double reach = up ? extreme.max.z : extreme.min.z;
    for (const auto& face : polyhedron.faces) {
        const auto [normal, centre] = plane_of(polyhedron, face);
        const bool leans = std::abs(normal.y) < kTolerance && normal.x > kTolerance &&
                           (up ? normal.z > kTolerance : normal.z < -kTolerance);
        const bool reaches = std::ranges::any_of(face, [&](std::uint32_t corner) {
            return std::abs(polyhedron.positions.at(corner).z - reach) < kTolerance;
        });
        if (leans && reaches) {
            return std::acos(std::abs(normal.z)) * 180.0 / std::numbers::pi;
        }
    }
    return std::nullopt;
}

TEST(Facets, ARoundBrilliantHas57FacetsAnd64GirdleFacets) {
    const Polyhedron polyhedron = facets(round(6.5));
    EXPECT_EQ(polyhedron.faces.size(), kBrilliantFacets + kGirdleFacets);
    // The girdle's facets are its vertical ones.
    const auto vertical =
        std::ranges::count_if(polyhedron.faces, [&](const std::vector<std::uint32_t>& face) {
            return std::abs(plane_of(polyhedron, face).first.z) < kTolerance;
        });
    EXPECT_EQ(static_cast<std::size_t>(vertical), kGirdleFacets);
}

TEST(Facets, ACuletIsThe58thFacet) {
    ProportionValues values = standard_values();
    values.culet = 0.02;
    const Polyhedron polyhedron = facets(round_with(6.5, values));
    EXPECT_EQ(polyhedron.faces.size(), kBrilliantFacets + 1 + kGirdleFacets);
    expect_closed(polyhedron);
    expect_planar(polyhedron, 6.5);
    // 2 % of the diameter across its corners, as `ProportionValues` says.
    const auto lowest = std::ranges::min(polyhedron.positions, {}, &Point3::z);
    double corner = 0.0;
    for (const Point3& point : polyhedron.positions) {
        if (std::abs(point.z - lowest.z) < kTolerance) {
            corner = std::max(corner, std::hypot(point.x, point.y));
        }
    }
    EXPECT_NEAR(2.0 * corner, 0.02 * 6.5, kTolerance);
}

TEST(Facets, EveryFaceIsPlanar) { expect_planar(facets(round(6.5)), 6.5); }

TEST(Facets, TheSurfaceIsClosed) { expect_closed(facets(round(6.5))); }

TEST(Facets, TheStoneIsConvex) { expect_convex(facets(round(6.5)), 6.5); }

TEST(Facets, NoTwoPositionsCoincide) {
    const Polyhedron polyhedron = facets(round(6.5));
    for (std::size_t first = 0; first < polyhedron.positions.size(); ++first) {
        for (std::size_t second = first + 1; second < polyhedron.positions.size(); ++second) {
            const Point3& lhs = polyhedron.positions.at(first);
            const Point3& rhs = polyhedron.positions.at(second);
            EXPECT_GE(std::hypot(lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z), kCoincidence);
        }
    }
}

TEST(Facets, TheCrownAndPavilionAnglesAreRecoveredFromThePositions) {
    const Polyhedron polyhedron = facets(round(6.5));
    const std::optional<double> crown = facet_angle_at_zero(polyhedron, true);
    const std::optional<double> pavilion = facet_angle_at_zero(polyhedron, false);
    ASSERT_TRUE(crown.has_value());
    ASSERT_TRUE(pavilion.has_value());
    EXPECT_NEAR(*crown, 34.5, 1e-9);
    EXPECT_NEAR(*pavilion, 40.75, 1e-9);
}

TEST(Facets, TheTableAndTheDepthFollowTheProportions) {
    const double diameter = 6.5;
    const Polyhedron polyhedron = facets(round(diameter));
    const auto extreme = std::ranges::minmax(polyhedron.positions, {}, &Point3::z);
    const double radius = diameter / 2.0;
    const double half_girdle = 0.03 * diameter / 2.0;
    const double degrees = std::numbers::pi / 180.0;
    // Pointed culet: the mains meet on the axis.
    EXPECT_NEAR(extreme.min.z, -half_girdle - (radius * std::tan(40.75 * degrees)), kTolerance);
    EXPECT_NEAR(extreme.max.z, half_girdle + (radius * (1.0 - 0.56) * std::tan(34.5 * degrees)),
                kTolerance);
    // The table's corners lie 56 % of the diameter across.
    double corner = 0.0;
    for (const Point3& point : polyhedron.positions) {
        if (std::abs(point.z - extreme.max.z) < kTolerance) {
            corner = std::max(corner, std::hypot(point.x, point.y));
        }
    }
    EXPECT_NEAR(2.0 * corner, 0.56 * diameter, kTolerance);
    // Total depth about 61 %, the trade's figure for these proportions.
    EXPECT_NEAR((extreme.max.z - extreme.min.z) / diameter, 0.612, 0.002);
}

/// How far from the axis the tip above (or below) the girdle lies, half way
/// between two mains: the star's tip, or the lower halves'. Of the
/// vertices in that half-plane short of the girdle, the one farthest out.
double tip_radius(const Polyhedron& polyhedron, double radius, bool above) {
    double tip = 0.0;
    for (const Point3& point : polyhedron.positions) {
        const double from_axis = std::hypot(point.x, point.y);
        const bool between_mains =
            from_axis > kTolerance &&
            std::abs(std::atan2(point.y, point.x) - (std::numbers::pi / 8.0)) < kTolerance;
        if (between_mains && from_axis < radius - kTolerance && (point.z > 0.0) == above) {
            tip = std::max(tip, from_axis);
        }
    }
    return tip;
}

TEST(Facets, TheStarAndLowerHalfLengthsFollowTheProportions) {
    // The standard pair, and another, so that a formula right at one value
    // only still fails.
    for (const auto& [star, lower_half] : {std::pair{0.50, 0.80}, std::pair{0.60, 0.70}}) {
        SCOPED_TRACE(star);
        ProportionValues values = standard_values();
        values.star = star;
        values.lower_half = lower_half;
        values.culet = 0.02;
        const double diameter = 6.5;
        const double radius = diameter / 2.0;
        const Polyhedron polyhedron = facets(round_with(diameter, values));
        // From the table's edge, half way between two corners, to the girdle.
        const double table_edge = radius * values.table * std::cos(std::numbers::pi / 8.0);
        EXPECT_NEAR((tip_radius(polyhedron, radius, true) - table_edge) / (radius - table_edge),
                    star, kTolerance);
        // From the girdle to the axis.
        EXPECT_NEAR((radius - tip_radius(polyhedron, radius, false)) / radius, lower_half,
                    kTolerance);
    }
}

TEST(Facets, ASixAndAHalfMillimetreRoundDiamondIsOneCarat) {
    // The trade's reference point: 6.5 mm is a 1 ct round brilliant.
    EXPECT_NEAR(estimate_carat(round(6.5)).value(), 1.0, 0.05);
}

TEST(Facets, TheCaratEstimateWeighsByTheMaterial) {
    const double diamond = estimate_carat(round(6.5)).value();
    const double zirconia = estimate_carat(round(6.5, GemMaterial::CubicZirconia)).value();
    EXPECT_NEAR(zirconia / diamond, 5.80 / 3.52, kTolerance);
}

TEST(Facets, VolumeScalesWithTheCubeOfTheDiameter) {
    // Above 0.67 mm the girdle is its 3 %, so the stones are similar.
    const double small = volume(facets(round(2.0)));
    const double large = volume(facets(round(6.0)));
    EXPECT_GT(small, 0.0);
    EXPECT_NEAR(large / small, 27.0, 1e-9 * 27.0);
}

TEST(Facets, VolumeOfAUnitCube) {
    Polyhedron cube;
    cube.positions = {{.x = 0, .y = 0, .z = 0}, {.x = 1, .y = 0, .z = 0}, {.x = 1, .y = 1, .z = 0},
                      {.x = 0, .y = 1, .z = 0}, {.x = 0, .y = 0, .z = 1}, {.x = 1, .y = 0, .z = 1},
                      {.x = 1, .y = 1, .z = 1}, {.x = 0, .y = 1, .z = 1}};
    cube.faces = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4},
                  {3, 7, 6, 2}, {0, 4, 7, 3}, {1, 2, 6, 5}};
    EXPECT_NEAR(volume(cube), 1.0, kTolerance);
    // Shifted far from the origin: the same volume.
    for (Point3& point : cube.positions) {
        point.x += 100.0;
        point.z -= 50.0;
    }
    EXPECT_NEAR(volume(cube), 1.0, 1e-9);
}

TEST(Facets, VolumeOfAMalformedPolyhedronIsNotANumber) {
    Polyhedron broken;
    broken.positions = {
        {.x = 0, .y = 0, .z = 0}, {.x = 1, .y = 0, .z = 0}, {.x = 0, .y = 1, .z = 0}};
    broken.faces = {{0, 1, 7}};
    EXPECT_TRUE(std::isnan(volume(broken)));
    // Faces too short to enclose anything add nothing.
    broken.faces = {{}, {0, 1}};
    EXPECT_NEAR(volume(broken), 0.0, kTolerance);
}

TEST(Facets, TheFramePlacesTheStone) {
    const auto frame =
        Frame::make(Point3{.x = 10.0, .y = -4.0, .z = 2.0}, Vector3{.x = 1.0, .y = 1.0, .z = 0.0},
                    Vector3{.x = 0.0, .y = 0.0, .z = 1.0});
    ASSERT_TRUE(frame.has_value());
    const Polyhedron at_world = facets(round(6.5));
    const Polyhedron placed = facets(round(6.5, GemMaterial::Diamond, *frame));
    ASSERT_EQ(placed.positions.size(), at_world.positions.size());
    ASSERT_EQ(placed.faces, at_world.faces);
    for (std::size_t index = 0; index < placed.positions.size(); ++index) {
        const Point3 expected = frame->place(at_world.positions.at(index));
        EXPECT_NEAR(placed.positions.at(index).x, expected.x, kTolerance);
        EXPECT_NEAR(placed.positions.at(index).y, expected.y, kTolerance);
        EXPECT_NEAR(placed.positions.at(index).z, expected.z, kTolerance);
    }
    EXPECT_NEAR(volume(placed), volume(at_world), 1e-9 * volume(at_world));
    expect_closed(placed);
    expect_planar(placed, 6.5);
}

/// The shortest vertical edge, where two girdle facets meet: the girdle's
/// thinnest place, in its scallops.
double thinnest_girdle(const Polyhedron& polyhedron) {
    double thinnest = std::numeric_limits<double>::infinity();
    for (const auto& face : polyhedron.faces) {
        for (std::size_t index = 0; index < face.size(); ++index) {
            const Point3& from = polyhedron.positions.at(face.at(index));
            const Point3& to = polyhedron.positions.at(face.at((index + 1) % face.size()));
            if (std::hypot(from.x - to.x, from.y - to.y) < kTolerance) {
                thinnest = std::min(thinnest, std::abs(from.z - to.z));
            }
        }
    }
    return thinnest;
}

TEST(Facets, TheScallopsThinTheGirdleByAbout1Point7PerCent) {
    const double diameter = 6.5;
    const double thinnest = thinnest_girdle(facets(round(diameter)));
    EXPECT_GT(thinnest, 0.0);
    // 1.7 % of the diameter, as gem.hpp says.
    EXPECT_NEAR(((0.03 * diameter) - thinnest) / diameter, 0.017, 0.0005);
}

TEST(Facets, TheSmallestAndLargestStonesAreWhole) {
    for (const double diameter : {GemSize::kMinimum, GemSize::kMaximum}) {
        SCOPED_TRACE(diameter);
        const Polyhedron polyhedron = facets(round(diameter));
        EXPECT_EQ(polyhedron.faces.size(), kBrilliantFacets + kGirdleFacets);
        expect_closed(polyhedron);
        expect_planar(polyhedron, diameter);
        expect_convex(polyhedron, diameter);
    }
}

TEST(Facets, EveryCornerOfTheProportionRangesKeepsTheLayout) {
    const std::array<std::pair<double, double>, 7> ranges{{
        {Proportions::kTableMinimum, Proportions::kTableMaximum},
        {Proportions::kCrownAngleMinimum, Proportions::kCrownAngleMaximum},
        {Proportions::kPavilionAngleMinimum, Proportions::kPavilionAngleMaximum},
        {Proportions::kGirdleMinimum, Proportions::kGirdleMaximum},
        {Proportions::kStarMinimum, Proportions::kStarMaximum},
        {Proportions::kLowerHalfMinimum, Proportions::kLowerHalfMaximum},
        {0.0, Proportions::kCuletMaximum},
    }};
    for (unsigned corner = 0; corner < (1U << ranges.size()); ++corner) {
        std::array<double, 7> pick{};
        for (std::size_t index = 0; index < ranges.size(); ++index) {
            pick.at(index) =
                ((corner >> index) & 1U) != 0 ? ranges.at(index).second : ranges.at(index).first;
        }
        const ProportionValues values{.table = pick.at(0),
                                      .crown_angle = Degrees{pick.at(1)},
                                      .pavilion_angle = Degrees{pick.at(2)},
                                      .girdle = pick.at(3),
                                      .star = pick.at(4),
                                      .lower_half = pick.at(5),
                                      .culet = pick.at(6)};
        SCOPED_TRACE(corner);
        const Polyhedron polyhedron = facets(round_with(6.5, values));
        const double thinnest = thinnest_girdle(polyhedron);
        EXPECT_GT(thinnest, 0.0);
        EXPECT_LT((values.girdle * 6.5) - thinnest, 0.022 * 6.5);  // As gem.hpp says.
        const std::size_t culet = values.culet > 0.0 ? 1 : 0;
        EXPECT_EQ(polyhedron.faces.size(), kBrilliantFacets + culet + kGirdleFacets);
        expect_closed(polyhedron);
        expect_planar(polyhedron, 6.5);
    }
}

// --- Fancy brilliants --------------------------------------------------------

constexpr std::array kFancyCuts{Cut::Oval, Cut::Pear, Cut::Marquise, Cut::Cushion, Cut::Heart};

Gem fancy(Cut cut, double length, double width, const ProportionValues& values = standard_values(),
          GemMaterial material = GemMaterial::Diamond) {
    return Gem::make(cut, GemSize::length_width(Millimetres{length}, Millimetres{width}).value(),
                     material, Frame::world(), Proportions::make(values).value())
        .value();
}

/// A `cut` stone `length` long at the cut's standard ratio.
Gem fancy_at_ratio(Cut cut, double length) {
    return Gem::make(cut, GemSize::diameter(Millimetres{length}).value(), GemMaterial::Diamond,
                     Frame::world())
        .value();
}

struct Extent {
    double length;
    double width;
};

Extent extent_of(const Polyhedron& polyhedron) {
    const auto x = std::ranges::minmax(polyhedron.positions, {}, &Point3::x);
    const auto y = std::ranges::minmax(polyhedron.positions, {}, &Point3::y);
    return {.length = x.max.x - x.min.x, .width = y.max.y - y.min.y};
}

Extent extent_of(const Outline& outline) {
    const auto x = std::ranges::minmax(outline.points, {}, &Point2::x);
    const auto y = std::ranges::minmax(outline.points, {}, &Point2::y);
    return {.length = x.max.x - x.min.x, .width = y.max.y - y.min.y};
}

/// The area `outline` encloses, positive if it runs counter-clockwise.
double signed_area(const Outline& outline) {
    double twice = 0.0;
    for (std::size_t index = 0; index < outline.points.size(); ++index) {
        const Point2& from = outline.points.at(index);
        const Point2& to = outline.points.at((index + 1) % outline.points.size());
        twice += (from.x * to.y) - (to.x * from.y);
    }
    return twice / 2.0;
}

/// Whether every turn of `outline` is to the left.
bool turns_left_only(const Outline& outline) {
    const std::size_t count = outline.points.size();
    for (std::size_t index = 0; index < count; ++index) {
        const Point2& before = outline.points.at(index);
        const Point2& here = outline.points.at((index + 1) % count);
        const Point2& after = outline.points.at((index + 2) % count);
        if (((here.x - before.x) * (after.y - here.y)) -
                ((here.y - before.y) * (after.x - here.x)) <
            0.0) {
            return false;
        }
    }
    return true;
}

/// `length` by the widths `cut` is made at its standard ratio, as long as
/// it is wide, and at its longest.
std::array<std::pair<double, double>, 3> sizes_of(Cut cut, double length) {
    return {{{length, length / standard_ratio(cut)},
             {length, length},
             {length, length / maximum_ratio(cut)}}};
}

/// Degrees: an angle found again from positions rounded to doubles.
constexpr double kAngleTolerance = 1e-6;

/// The steepest facet of `polyhedron` that touches its table, a star or a
/// bezel, in degrees from the girdle plane.
double steepest_by_the_table(const Polyhedron& polyhedron) {
    const double table = std::ranges::max(polyhedron.positions, {}, &Point3::z).z;
    double steepest = 0.0;
    for (const auto& face : polyhedron.faces) {
        const auto [normal, centre] = plane_of(polyhedron, face);
        const bool on_table = std::ranges::any_of(face, [&](std::uint32_t corner) {
            return polyhedron.positions.at(corner).z > table - kTolerance;
        });
        if (on_table && normal.z > kTolerance) {
            steepest = std::max(steepest, std::acos(normal.z) * 180.0 / std::numbers::pi);
        }
    }
    return steepest;
}

std::size_t upright_faces(const Polyhedron& polyhedron) {
    return static_cast<std::size_t>(
        std::ranges::count_if(polyhedron.faces, [&polyhedron](const auto& face) {
            return std::abs(plane_of(polyhedron, face).first.z) < kTolerance;
        }));
}

/// The thinnest place of a girdle between two of its facets; 0 where one is
/// cut through, and so is not two upright edges wide.
double girdle_all_round(const Polyhedron& polyhedron) {
    double thinnest = std::numeric_limits<double>::infinity();
    for (const auto& face : polyhedron.faces) {
        if (std::abs(plane_of(polyhedron, face).first.z) > kTolerance) {
            continue;
        }
        std::size_t upright = 0;
        for (std::size_t index = 0; index < face.size(); ++index) {
            const Point3& from = polyhedron.positions.at(face.at(index));
            const Point3& to = polyhedron.positions.at(face.at((index + 1) % face.size()));
            if (std::hypot(from.x - to.x, from.y - to.y) < kTolerance) {
                ++upright;
                thinnest = std::min(thinnest, std::abs(from.z - to.z));
            }
        }
        if (upright < 2) {
            return 0.0;
        }
    }
    return thinnest;
}

// #105: at the standard proportions the halves cut 16 of an 8 mm cushion's
// 48 girdle facets through.
TEST(FancyFacets, TheGirdleKeepsAQuarterOfItsThicknessAllRound) {
    for (const Cut cut : kFancyCuts) {
        for (const auto& [length, width] : sizes_of(cut, 9.0)) {
            SCOPED_TRACE(testing::Message() << facts(cut).key << " " << length << "x" << width);
            const Gem gem = fancy(cut, length, width);
            EXPECT_GE(girdle_all_round(facets(gem)),
                      (0.25 * gem.girdle_thickness().value()) - kTolerance);
        }
    }
    // As many as a round has, and hardly thinner than a round's 0.43.
    const Gem cushion = fancy(Cut::Cushion, 8.0, 8.0);
    EXPECT_EQ(upright_faces(facets(cushion)), kGirdleFacets);
    EXPECT_NEAR(girdle_all_round(facets(cushion)) / cushion.girdle_thickness().value(), 0.41,
                0.005);
}

// #104: by a point the stars were up to 9° steeper than the bezels, and
// the point's own bezel and main lay under the halves beside them.
TEST(FancyFacets, APointHasTheFacetsOfARoundAndNoSteeperStars) {
    for (const Cut cut : {Cut::Pear, Cut::Marquise}) {
        for (const auto& [length, width] : sizes_of(cut, 9.0)) {
            SCOPED_TRACE(testing::Message() << facts(cut).key << " " << length << "x" << width);
            const Polyhedron polyhedron = facets(fancy(cut, length, width));
            EXPECT_EQ(polyhedron.faces.size() - upright_faces(polyhedron), kBrilliantFacets);
            EXPECT_LE(steepest_by_the_table(polyhedron),
                      standard_values().crown_angle.value() + kAngleTolerance);
        }
    }
}

/// The shallowest facet under the girdle of `polyhedron` but a culet, in
/// degrees from the girdle plane.
double shallowest_below(const Polyhedron& polyhedron) {
    double shallowest = std::numeric_limits<double>::infinity();
    for (const auto& face : polyhedron.faces) {
        const Normal normal = plane_of(polyhedron, face).first;
        if (normal.z < -kTolerance && normal.z > kTolerance - 1.0) {
            shallowest = std::min(shallowest, std::acos(-normal.z) * 180.0 / std::numbers::pi);
        }
    }
    return shallowest;
}

// The corner halves of a long cushion are a little shallower than its mains
// wherever their tip is: it stays where the proportion puts it.
TEST(FancyFacets, ALongCushionsLowerHalvesFollowTheirProportion) {
    ProportionValues shorter = standard_values();
    shorter.lower_half = 0.8;
    ProportionValues longer = standard_values();
    longer.lower_half = 0.9;
    const Polyhedron one = facets(fancy(Cut::Cushion, 7.5, 5.0, shorter));
    const Polyhedron other = facets(fancy(Cut::Cushion, 7.5, 5.0, longer));
    EXPECT_GT(std::abs(volume(one) - volume(other)), 1e-4 * volume(one));
    EXPECT_GT(shallowest_below(one), shorter.pavilion_angle.value() - 0.5);
}

// A long star lowers the tip the point's bezel passes through, until the
// stars on either side of it would meet over the bezel and bury it.
TEST(FancyFacets, ALongStarLeavesAPointItsBezel) {
    ProportionValues values = standard_values();
    values.star = Proportions::kStarMaximum;
    for (const double table : {Proportions::kTableMinimum, values.table}) {
        values.table = table;
        for (const Cut cut : {Cut::Pear, Cut::Marquise}) {
            for (const double ratio : {standard_ratio(cut), maximum_ratio(cut)}) {
                SCOPED_TRACE(testing::Message() << facts(cut).key << " " << ratio << " " << table);
                const Polyhedron polyhedron = facets(fancy(cut, 8.0, 8.0 / ratio, values));
                EXPECT_EQ(polyhedron.faces.size() - upright_faces(polyhedron), kBrilliantFacets);
            }
        }
    }
}

TEST(FancyFacets, EveryFancyCutIsClosedAndPlanar) {
    for (const Cut cut : kFancyCuts) {
        for (const auto& [length, width] : sizes_of(cut, 9.0)) {
            SCOPED_TRACE(testing::Message() << facts(cut).key << " " << length << "x" << width);
            const Polyhedron polyhedron = facets(fancy(cut, length, width));
            expect_closed(polyhedron);
            expect_planar(polyhedron, length);
            EXPECT_GT(volume(polyhedron), 0.0);
        }
    }
}

TEST(FancyFacets, EveryCutButTheHeartIsConvex) {
    for (const Cut cut : {Cut::Oval, Cut::Pear, Cut::Marquise, Cut::Cushion}) {
        SCOPED_TRACE(facts(cut).key);
        expect_convex(facets(fancy_at_ratio(cut, 8.0)), 8.0);
    }
}

TEST(FancyFacets, TheOutlineAndTheStoneAreTheLengthAndTheWidth) {
    for (const Cut cut : kFancyCuts) {
        for (const auto& [length, width] : sizes_of(cut, 7.3)) {
            SCOPED_TRACE(testing::Message() << facts(cut).key << " " << length << "x" << width);
            const Gem gem = fancy(cut, length, width);
            const Extent outline = extent_of(girdle_outline(gem));
            EXPECT_NEAR(outline.length, length, kTolerance * length);
            EXPECT_NEAR(outline.width, width, kTolerance * length);
            const Extent stone = extent_of(facets(gem));
            EXPECT_NEAR(stone.length, length, kTolerance * length);
            EXPECT_NEAR(stone.width, width, kTolerance * length);
        }
    }
}

TEST(FancyFacets, TheOutlineRunsCounterClockwiseAndOnlyTheHeartsTurnsBack) {
    for (const Cut cut : kFancyCuts) {
        SCOPED_TRACE(facts(cut).key);
        const Outline outline = girdle_outline(fancy_at_ratio(cut, 8.0));
        EXPECT_GT(outline.points.size(), kGirdleFacets / 2);
        EXPECT_GT(signed_area(outline), 0.0);
        EXPECT_EQ(turns_left_only(outline), cut != Cut::Heart);
    }
}

TEST(FancyFacets, ARoundsOutlineIsItsSixtyFourGirdleFacets) {
    const Outline outline = girdle_outline(round(6.5));
    EXPECT_EQ(outline.points.size(), kGirdleFacets);
    EXPECT_TRUE(turns_left_only(outline));
    const Extent extent = extent_of(outline);
    EXPECT_NEAR(extent.length, 6.5, kTolerance);
    EXPECT_NEAR(extent.width, 6.5, kTolerance);
}

double depth_share(const Polyhedron& polyhedron, double width) {
    const auto z = std::ranges::minmax(polyhedron.positions, {}, &Point3::z);
    return (z.max.z - z.min.z) / width;
}

TEST(FancyFacets, TheDepthIsTheRoundsAgainstTheWidth) {
    // As on a round of the same proportions: 61.2 % of the width (gems.md).
    for (const Cut cut : {Cut::Oval, Cut::Pear, Cut::Marquise, Cut::Cushion}) {
        SCOPED_TRACE(facts(cut).key);
        EXPECT_NEAR(depth_share(facets(fancy_at_ratio(cut, 9.0)), 9.0 / standard_ratio(cut)), 0.612,
                    0.0005);
    }
    // A heart's girdle comes nearer its middle at the cleft than a round's
    // does, and its mains slope at the round's angle from there: its culet is
    // higher, at about half its width (gems.md).
    const double heart = depth_share(facets(fancy_at_ratio(Cut::Heart, 9.0)), 9.0);
    EXPECT_LT(heart, 0.612);
    EXPECT_GT(heart, 0.5);
}

TEST(FancyFacets, TheHeartIsItsOwnMirrorAcrossItsLength) {
    const Polyhedron polyhedron = facets(fancy_at_ratio(Cut::Heart, 8.0));
    for (const Point3& point : polyhedron.positions) {
        EXPECT_TRUE(std::ranges::any_of(polyhedron.positions, [&point](const Point3& each) {
            return std::hypot(each.x - point.x, each.y + point.y, each.z - point.z) < kTolerance;
        }));
    }
}

TEST(FancyFacets, TheHeartsTableAndPointBezelAreOneFaceAcrossTheJoin) {
    const Polyhedron polyhedron = facets(fancy_at_ratio(Cut::Heart, 8.0));
    std::size_t tables = 0;
    std::size_t point_bezels = 0;
    for (const auto& face : polyhedron.faces) {
        const auto [normal, centre] = plane_of(polyhedron, face);
        tables += normal.z > 1.0 - kTolerance ? 1U : 0U;
        point_bezels +=
            std::abs(normal.y) < kTolerance && normal.x > kTolerance && normal.z > kTolerance ? 1U
                                                                                              : 0U;
    }
    EXPECT_EQ(tables, 1U);
    EXPECT_EQ(point_bezels, 1U);
    // And no position lies on a straight edge between two faces only.
    std::vector<int> uses(polyhedron.positions.size(), 0);
    for (const auto& face : polyhedron.faces) {
        for (const std::uint32_t index : face) {
            ++uses.at(index);
        }
    }
    EXPECT_TRUE(std::ranges::all_of(uses, [](int count) { return count >= 3; }));
}

TEST(FancyFacets, TheHeartsCleftIsACreaseNotAFacet) {
    // The stone is not convex: some position lies outside a facet's plane,
    // in the cleft.
    const Polyhedron polyhedron = facets(fancy_at_ratio(Cut::Heart, 8.0));
    double farthest = 0.0;
    for (const auto& face : polyhedron.faces) {
        const auto [normal, centre] = plane_of(polyhedron, face);
        for (const Point3& point : polyhedron.positions) {
            farthest = std::max(farthest, signed_distance(normal, centre, point));
        }
    }
    EXPECT_GT(farthest, 0.1);
}

TEST(FancyFacets, OneSizeIsTheLengthAndTheWidthComesFromTheRatio) {
    for (const Cut cut : kFancyCuts) {
        SCOPED_TRACE(facts(cut).key);
        const Extent extent = extent_of(facets(fancy_at_ratio(cut, 8.0)));
        EXPECT_NEAR(extent.length, 8.0, kTolerance * 8.0);
        EXPECT_NEAR(extent.length / extent.width, standard_ratio(cut), kTolerance);
    }
}

TEST(FancyFacets, CaratsAgainstPublishedSizes) {
    // International Gem Society, "Diamond Measurements: What You Should Know
    // Before You Buy" (updated 2023-05-16,
    // https://www.gemsociety.org/article/diamond-measurements/): a 1.01 ct
    // oval 7.96 x 5.6 mm and a 1.01 ct marquise 9.83 x 5.05 mm. Brilliant
    // Earth, "MM to Carat Weight Conversion Charts" (updated 2026-12-11,
    // https://www.brilliantearth.com/guides/mm-to-carat-conversion/): a
    // 1 ct oval 8 x 5.5 mm. Each stone is cut to its own depth and outline,
    // so within 10 %.
    EXPECT_NEAR(estimate_carat(fancy(Cut::Oval, 7.96, 5.6)).value(), 1.01, 0.101);
    EXPECT_NEAR(estimate_carat(fancy(Cut::Marquise, 9.83, 5.05)).value(), 1.01, 0.101);
    EXPECT_NEAR(estimate_carat(fancy(Cut::Oval, 8.0, 5.5)).value(), 1.0, 0.1);
}

struct Published {
    double length;
    double width;
    double carats;
};

/// The mean, over `chart`, of the estimated against the published weight.
double estimated_over_published(Cut cut, const std::vector<Published>& chart) {
    double sum = 0.0;
    for (const Published& stone : chart) {
        sum += estimate_carat(fancy(cut, stone.length, stone.width)).value() / stone.carats;
    }
    return sum / static_cast<double>(chart.size());
}

// Brilliant Earth's chart (above, updated 2026-12-16), whole but for two
// rows out of step with those beside them: a 4.5 ct pear of 15 x 7 mm and a
// 4.5 ct heart of 11.5 x 7.5 mm. Its sizes are rounded to half a millimetre,
// which moves a weight by over 10 %: so the mean of them all.
TEST(FancyFacets, CaratsAgainstAPublishedChart) {
    EXPECT_NEAR(estimated_over_published(Cut::Pear, {{7.0, 4.5, 0.5},
                                                     {9.0, 5.5, 1.0},
                                                     {9.5, 6.0, 1.25},
                                                     {10.0, 6.5, 1.5},
                                                     {11.0, 7.0, 2.0},
                                                     {12.0, 7.5, 2.5},
                                                     {13.0, 8.0, 3.0},
                                                     {13.5, 8.5, 3.5},
                                                     {14.5, 9.0, 4.0},
                                                     {15.5, 9.5, 5.0}}),
                1.0, 0.1);
    EXPECT_NEAR(estimated_over_published(Cut::Heart, {{5.5, 5.0, 0.5},
                                                      {7.0, 6.0, 1.0},
                                                      {7.6, 6.5, 1.25},
                                                      {8.0, 7.0, 1.5},
                                                      {9.0, 8.0, 2.0},
                                                      {9.5, 8.5, 2.5},
                                                      {10.0, 9.0, 3.0},
                                                      {10.5, 9.5, 3.5},
                                                      {11.0, 10.0, 4.0},
                                                      {12.0, 10.5, 5.0}}),
                1.0, 0.1);
    // Cut to a round's proportions, a cushion is lighter than those on sale
    // (docs/gems.md, #231): this holds the estimate where it is known to be.
    EXPECT_NEAR(estimated_over_published(Cut::Cushion, {{4.5, 4.5, 0.5},
                                                        {5.7, 5.7, 1.0},
                                                        {6.2, 6.2, 1.25},
                                                        {6.5, 6.5, 1.5},
                                                        {7.3, 7.3, 2.0},
                                                        {8.0, 8.0, 2.5},
                                                        {8.3, 8.3, 3.0},
                                                        {8.7, 8.7, 3.5},
                                                        {9.0, 9.0, 4.0},
                                                        {9.5, 9.5, 4.5},
                                                        {10.0, 10.0, 5.0}}),
                0.85, 0.02);
}

// A marquise whose points' sides turn by a hair less than a whole number
// of the girdle's 5.625° steps: that step's tangent touches the arc a hair
// beside the point, and must not add a sliver facet there. With the width
// 1, a side meets the point square to (L/2, (L² - 1)/4), turned
// atan((L² - 1)/2L) from x; turned by an angle with tangent t, L = t +
// √(t² + 1).
TEST(FancyFacets, AGirdleStepOnAPointsSideAddsNoSliver) {
    const double turn = std::tan((33.75 * std::numbers::pi / 180.0) - 1e-4);
    const double ratio = turn + std::sqrt((turn * turn) + 1.0);
    const Polyhedron polyhedron = facets(fancy(Cut::Marquise, 5.0 * ratio, 5.0));
    expect_closed(polyhedron);
    expect_planar(polyhedron, 5.0 * ratio);
    double shortest = std::numeric_limits<double>::infinity();
    for (const auto& face : polyhedron.faces) {
        for (std::size_t at = 0; at < face.size(); ++at) {
            const Point3& from = polyhedron.positions.at(face.at(at));
            const Point3& to = polyhedron.positions.at(face.at((at + 1) % face.size()));
            shortest = std::min(shortest, std::hypot(to.x - from.x, to.y - from.y, to.z - from.z));
        }
    }
    EXPECT_GT(shortest, 1e-3);
}

// #101: at these proportions two corners of the stone come within a
// millionth of a millimetre of each other and are made one, which left the
// faces round them up to 1.6e-7 of the length off their planes.
TEST(FancyFacets, CornersThatNearlyMeetLeaveEveryFaceInItsPlane) {
    struct Case {
        double length;
        double width;
        double table;
        double crown;
        double pavilion;
        double girdle;
        double star;
        double lower_half;
        double culet;
    };
    for (const Case& each : {Case{1.7, 0.6, 0.52, 37.0, 42.0, 0.075, 0.45, 0.75, 0.03935251184},
                             Case{2.4, 0.9, 0.59, 37.0, 39.5, 0.045, 0.65, 0.75, 0.01750685763},
                             Case{2.5, 1.0, 0.60, 34.5, 41.0, 0.07, 0.5, 0.65, 0.01595472144},
                             Case{3.3, 1.3, 0.61, 26.0, 39.5, 0.03, 0.5, 0.75, 0.00317394402},
                             Case{7.0, 2.5, 0.65, 37.0, 40.0, 0.05, 0.45, 0.85, 0.03521360637}}) {
        SCOPED_TRACE(testing::Message() << each.length << "x" << each.width);
        const Polyhedron polyhedron = facets(fancy(Cut::Cushion, each.length, each.width,
                                                   {.table = each.table,
                                                    .crown_angle = Degrees{each.crown},
                                                    .pavilion_angle = Degrees{each.pavilion},
                                                    .girdle = each.girdle,
                                                    .star = each.star,
                                                    .lower_half = each.lower_half,
                                                    .culet = each.culet}));
        expect_closed(polyhedron);
        expect_planar(polyhedron, each.length);
    }
}

// #101: with a table of 60 %, a point where a bezel crosses the table's
// height lay within a millionth of a millimetre of the top of a girdle edge,
// of the box still being cut. The table's face left one of the two out, and
// these ovals were open.
TEST(FancyFacets, AnOvalTwiceAsLongAsWideIsClosedWithAnyTable) {
    ProportionValues values = standard_values();
    for (const double table : {0.56, 0.59, 0.60, 0.61}) {
        values.table = table;
        for (int tenths = 10; tenths <= 50; tenths += 2) {
            const double width = static_cast<double>(tenths) / 10.0;
            SCOPED_TRACE(testing::Message() << width << " " << table);
            const Polyhedron polyhedron = facets(fancy(Cut::Oval, 2.0 * width, width, values));
            expect_closed(polyhedron);
            expect_planar(polyhedron, 2.0 * width);
        }
    }
}

// An oval half a nanometre longer than wide would have a keel as short.
TEST(FancyFacets, AGemAHairLongerThanWideEndsInAPoint) {
    for (const double over : {1e-9, 1e-7, 5e-7, 2e-6, 9e-6, 1.1e-5, 1e-4}) {
        for (const Cut cut : kFancyCuts) {
            SCOPED_TRACE(testing::Message() << facts(cut).key << " " << over);
            const Polyhedron polyhedron = facets(fancy(cut, 5.0 + over, 5.0));
            expect_closed(polyhedron);
            expect_planar(polyhedron, 5.0);
            EXPECT_NEAR(extent_of(polyhedron).length, 5.0 + over, 1e-5);
        }
    }
}

// #101: at these ratios the corners that nearly meet are the mains', which
// no table, star, lower half or culet moves.
TEST(FancyFacets, MainsThatNearlyMeetLeaveEveryFaceInItsPlane) {
    for (const auto& [cut, length, width] :
         {std::tuple{Cut::Cushion, 5.96, 5.788}, std::tuple{Cut::Cushion, 8.752592, 8.5},
          std::tuple{Cut::Cushion, 29.99, 11.77}, std::tuple{Cut::Heart, 11.38, 10.19}}) {
        SCOPED_TRACE(testing::Message() << facts(cut).key << " " << length << "x" << width);
        const Polyhedron polyhedron = facets(fancy(cut, length, width));
        expect_closed(polyhedron);
        expect_planar(polyhedron, length);
    }
}

// A culet of a few millionths of a millimetre has sides too short to tell
// apart: it left stones open, and is made as the point it is.
TEST(Facets, ACuletTooSmallToHaveSidesIsAPoint) {
    ProportionValues values = standard_values();
    for (const double across : {1e-7, 1e-6, 2e-6, 5e-6, 1e-5}) {
        SCOPED_TRACE(across);
        values.culet = across;
        const Polyhedron polyhedron = facets(round_with(1.0, values));
        EXPECT_EQ(polyhedron.faces.size(), kBrilliantFacets + kGirdleFacets);
        expect_closed(polyhedron);
        expect_planar(polyhedron, 1.0);
    }
    values.culet = 1e-4;  // A tenth of a micrometre: still a culet.
    EXPECT_EQ(facets(round_with(1.0, values)).faces.size(), kBrilliantFacets + 1 + kGirdleFacets);
}

TEST(FancyFacets, TheSmallestAndLargestStonesAreWhole) {
    for (const Cut cut : kFancyCuts) {
        const double longest = maximum_ratio(cut);
        for (const auto& [length, width] :
             {std::pair{GemSize::kMinimum, GemSize::kMinimum},
              std::pair{GemSize::kMinimum * longest, GemSize::kMinimum},
              std::pair{GemSize::kMaximum, GemSize::kMaximum},
              std::pair{GemSize::kMaximum, GemSize::kMaximum / longest}}) {
            SCOPED_TRACE(testing::Message() << facts(cut).key << " " << length << "x" << width);
            const Polyhedron polyhedron = facets(fancy(cut, length, width));
            expect_closed(polyhedron);
            expect_planar(polyhedron, length);
        }
    }
}

TEST(FancyFacets, EveryCornerOfTheProportionRangesKeepsTheLayout) {
    const std::array<std::pair<double, double>, 7> ranges{{
        {Proportions::kTableMinimum, Proportions::kTableMaximum},
        {Proportions::kCrownAngleMinimum, Proportions::kCrownAngleMaximum},
        {Proportions::kPavilionAngleMinimum, Proportions::kPavilionAngleMaximum},
        {Proportions::kGirdleMinimum, Proportions::kGirdleMaximum},
        {Proportions::kStarMinimum, Proportions::kStarMaximum},
        {Proportions::kLowerHalfMinimum, Proportions::kLowerHalfMaximum},
        {0.0, Proportions::kCuletMaximum},
    }};
    for (const Cut cut : kFancyCuts) {
        for (unsigned corner = 0; corner < (1U << ranges.size()); ++corner) {
            std::array<double, 7> pick{};
            for (std::size_t index = 0; index < ranges.size(); ++index) {
                pick.at(index) = ((corner >> index) & 1U) != 0 ? ranges.at(index).second
                                                               : ranges.at(index).first;
            }
            const ProportionValues values{.table = pick.at(0),
                                          .crown_angle = Degrees{pick.at(1)},
                                          .pavilion_angle = Degrees{pick.at(2)},
                                          .girdle = pick.at(3),
                                          .star = pick.at(4),
                                          .lower_half = pick.at(5),
                                          .culet = pick.at(6)};
            SCOPED_TRACE(testing::Message() << facts(cut).key << " corner " << corner);
            // At its longest, the hardest place to keep the girdle.
            const double width = 8.0 / maximum_ratio(cut);
            const Gem gem = fancy(cut, 8.0, width, values);
            const Polyhedron polyhedron = facets(gem);
            EXPECT_GE(girdle_all_round(polyhedron),
                      (0.25 * gem.girdle_thickness().value()) - kTolerance);
            expect_closed(polyhedron);
            expect_planar(polyhedron, 8.0);
            const Extent extent = extent_of(polyhedron);
            EXPECT_NEAR(extent.length, 8.0, kTolerance * 8.0);
            EXPECT_NEAR(extent.width, width, kTolerance * 8.0);
            EXPECT_LE(steepest_by_the_table(polyhedron),
                      values.crown_angle.value() + kAngleTolerance);
        }
    }
}

// --- Step cuts ---------------------------------------------------------------

constexpr std::array kStepCuts{Cut::Emerald, Cut::Asscher, Cut::Baguette, Cut::Princess};

/// A `cut` stone `length` by `width` with `values` as its family's proportions.
Gem made_as(Cut cut, double length, double width, const ProportionValues& values) {
    return Gem::make(cut, GemSize::length_width(Millimetres{length}, Millimetres{width}).value(),
                     GemMaterial::Diamond, Frame::world(),
                     Proportions::make(family(cut), values).value())
        .value();
}

Gem made_as(Cut cut, double length, double width) {
    return made_as(cut, length, width, standard_proportions(cut).values());
}

/// How many faces of `polyhedron` are steps (neither flat nor upright),
/// and how many of those do not lie along a side of `outline`: whose
/// normal, seen from above, is not square to one of its sides.
struct StepCount {
    std::size_t steps;
    std::size_t astray;
};

StepCount count_steps(const Polyhedron& polyhedron, const Outline& outline) {
    StepCount count{.steps = 0, .astray = 0};
    const std::size_t sides = outline.points.size();
    for (const auto& face : polyhedron.faces) {
        const auto [normal, centre] = plane_of(polyhedron, face);
        const double across = std::hypot(normal.x, normal.y);
        if (across < kTolerance || std::abs(normal.z) < kTolerance) {
            continue;  // The table, a culet or a girdle facet.
        }
        ++count.steps;
        bool along = false;
        for (std::size_t index = 0; index < sides; ++index) {
            const Point2& from = outline.points.at(index);
            const Point2& to = outline.points.at((index + 1) % sides);
            const double run = std::hypot(to.x - from.x, to.y - from.y);
            // The side's outward normal: its direction turned clockwise.
            const double side_x = (to.y - from.y) / run;
            const double side_y = (from.x - to.x) / run;
            along = along || std::abs((normal.x / across) - side_x) +
                                     std::abs((normal.y / across) - side_y) <
                                 1e-9;
        }
        if (!along) {
            ++count.astray;
        }
    }
    return count;
}

/// The angles, in degrees and from the girdle in, of the steps whose
/// normals lean along +y, the crown's if `up`, the pavilion's otherwise.
std::vector<double> step_angles_along_y(const Polyhedron& polyhedron, bool up) {
    std::vector<std::pair<double, double>> found;  // (how far out, angle)
    for (const auto& face : polyhedron.faces) {
        const auto [normal, centre] = plane_of(polyhedron, face);
        if (std::abs(normal.x) < kTolerance && normal.y > kTolerance &&
            (up ? normal.z > kTolerance : normal.z < -kTolerance)) {
            found.emplace_back(centre.y, std::acos(std::abs(normal.z)) * 180.0 / std::numbers::pi);
        }
    }
    std::ranges::sort(found, std::greater{});
    std::vector<double> angles;
    for (const auto& [out, angle] : found) {
        angles.push_back(angle);
    }
    return angles;
}

TEST(StepFacets, EveryStepCutIsClosedPlanarConvexAndItsSize) {
    for (const Cut cut : kStepCuts) {
        for (const auto& [length, width] : sizes_of(cut, 9.0)) {
            SCOPED_TRACE(testing::Message() << facts(cut).key << " " << length << "x" << width);
            const Polyhedron polyhedron = facets(made_as(cut, length, width));
            expect_closed(polyhedron);
            expect_planar(polyhedron, length);
            expect_convex(polyhedron, length);
            EXPECT_GT(volume(polyhedron), 0.0);
            const Extent extent = extent_of(polyhedron);
            EXPECT_NEAR(extent.length, length, kTolerance * length);
            EXPECT_NEAR(extent.width, width, kTolerance * length);
        }
    }
}

TEST(StepFacets, EachCutHasItsFacets) {
    // Table, girdle, crown and pavilion steps (facets.hpp, gems.md): an
    // emerald's corners close half way down its pavilion, an asscher's
    // larger ones only near its point, and a princess's pavilion is a
    // plain step and two rings of chevrons.
    const std::array<std::pair<Cut, std::size_t>, 4> expected{{
        {Cut::Emerald, 1 + 8 + 24 + (8 + 8 + 4)},
        {Cut::Asscher, 1 + 8 + 24 + (8 + 8 + 8)},
        {Cut::Baguette, 1 + 4 + 12 + 12},
        {Cut::Princess, 1 + 4 + 12 + (4 + 16)},
    }};
    for (const auto& [cut, faces] : expected) {
        SCOPED_TRACE(facts(cut).key);
        EXPECT_EQ(facets(made_as(cut, 9.0, 9.0 / standard_ratio(cut))).faces.size(), faces);
    }
}

TEST(StepFacets, EveryStepLiesAlongAGirdleSide) {
    for (const Cut cut : {Cut::Emerald, Cut::Asscher, Cut::Baguette}) {
        SCOPED_TRACE(facts(cut).key);
        const Gem gem = made_as(cut, 9.0, 9.0 / standard_ratio(cut));
        const StepCount count = count_steps(facets(gem), girdle_outline(gem));
        EXPECT_GT(count.steps, 0U);
        EXPECT_EQ(count.astray, 0U);
    }
    // A princess's crown steps do; its chevrons, turned toward the corners,
    // are the 16 that do not.
    const Gem princess = made_as(Cut::Princess, 7.0, 7.0);
    const StepCount count = count_steps(facets(princess), girdle_outline(princess));
    EXPECT_EQ(count.steps, 12U + 4U + 16U);
    EXPECT_EQ(count.astray, 16U);
}

TEST(StepFacets, TheStepsFallByTheirBreaks) {
    // An emerald's crown steps at 35°, 28° and 21°, its pavilion's at 54°,
    // 43° and 35.5° (gem.hpp: the AGS's 7-7 and 11-7.5).
    const Polyhedron emerald = facets(made_as(Cut::Emerald, 9.0, 9.0 / 1.4));
    const std::vector<double> crown = step_angles_along_y(emerald, true);
    const std::vector<double> pavilion = step_angles_along_y(emerald, false);
    ASSERT_EQ(crown.size(), 3U);
    ASSERT_EQ(pavilion.size(), 3U);
    EXPECT_NEAR(crown.at(0), 35.0, 1e-7);
    EXPECT_NEAR(crown.at(1), 28.0, 1e-7);
    EXPECT_NEAR(crown.at(2), 21.0, 1e-7);
    EXPECT_NEAR(pavilion.at(0), 54.0, 1e-7);
    EXPECT_NEAR(pavilion.at(1), 43.0, 1e-7);
    EXPECT_NEAR(pavilion.at(2), 35.5, 1e-7);
    // A princess's one plain pavilion step is at its pavilion angle.
    const std::vector<double> princess =
        step_angles_along_y(facets(made_as(Cut::Princess, 7.0, 7.0)), false);
    ASSERT_EQ(princess.size(), 1U);
    EXPECT_NEAR(princess.at(0), 54.0, 1e-7);
}

TEST(StepFacets, APrincesssInnerChevronsMeetOnEachSidesMiddle) {
    // Its plain step reaches down past the outer chevrons on each side's
    // middle, so they stay by the corners; the inner ones meet there, on an
    // edge from that step down to the point: four such edges, one a side.
    const Polyhedron princess = facets(made_as(Cut::Princess, 7.0, 7.0));
    const double bottom = std::ranges::min(princess.positions, {}, &Point3::z).z;
    const auto on_a_middle = [](const Point3& point) {
        return std::abs(point.x) < kTolerance || std::abs(point.y) < kTolerance;
    };
    std::size_t meetings = 0;
    for (const std::vector<std::uint32_t>& face : princess.faces) {
        for (std::size_t index = 0; index < face.size(); ++index) {
            const Point3& from = princess.positions.at(face.at(index));
            const Point3& to = princess.positions.at(face.at((index + 1) % face.size()));
            if (from.z < 0.0 && to.z < 0.0 && on_a_middle(from) && on_a_middle(to)) {
                ++meetings;
                EXPECT_NEAR(std::min(from.z, to.z), bottom, kTolerance);
            }
        }
    }
    EXPECT_EQ(meetings, 4U * 2U);  // Each edge counted by both its facets.
}

TEST(StepFacets, TheTableIsItsShareOfTheWidth) {
    for (const Cut cut : kStepCuts) {
        SCOPED_TRACE(facts(cut).key);
        const double width = 9.0 / standard_ratio(cut);
        const Polyhedron polyhedron = facets(made_as(cut, 9.0, width));
        const double top = std::ranges::max(polyhedron.positions, {}, &Point3::z).z;
        double least = std::numeric_limits<double>::infinity();
        double most = -std::numeric_limits<double>::infinity();
        for (const Point3& point : polyhedron.positions) {
            if (std::abs(point.z - top) < kTolerance) {
                least = std::min(least, point.y);
                most = std::max(most, point.y);
            }
        }
        EXPECT_NEAR(most - least, standard_proportions(cut).values().table * width,
                    kTolerance * 9.0);
    }
}

TEST(StepFacets, AnEmeraldHasAKeelAndAnAsscherAPoint) {
    const auto lowest = [](const Polyhedron& polyhedron) {
        const double bottom = std::ranges::min(polyhedron.positions, {}, &Point3::z).z;
        return std::ranges::count_if(polyhedron.positions, [bottom](const Point3& point) {
            return std::abs(point.z - bottom) < kTolerance;
        });
    };
    EXPECT_EQ(lowest(facets(made_as(Cut::Emerald, 9.0, 9.0 / 1.4))), 2);
    EXPECT_EQ(lowest(facets(made_as(Cut::Baguette, 6.0, 3.0))), 2);
    EXPECT_EQ(lowest(facets(made_as(Cut::Asscher, 7.0, 7.0))), 1);
    EXPECT_EQ(lowest(facets(made_as(Cut::Princess, 7.0, 7.0))), 1);
}

TEST(StepFacets, ACuletIsAFlatAlongTheKeel) {
    ProportionValues values = standard_proportions(Cut::Emerald).values();
    values.culet = 0.05;
    const Polyhedron polyhedron = facets(made_as(Cut::Emerald, 9.0, 6.0, values));
    const double bottom = std::ranges::min(polyhedron.positions, {}, &Point3::z).z;
    double least = std::numeric_limits<double>::infinity();
    double most = -std::numeric_limits<double>::infinity();
    for (const Point3& point : polyhedron.positions) {
        if (std::abs(point.z - bottom) < kTolerance) {
            least = std::min(least, point.y);
            most = std::max(most, point.y);
        }
    }
    EXPECT_NEAR(most - least, 0.05 * 6.0, kTolerance * 9.0);
    EXPECT_EQ(facets(made_as(Cut::Emerald, 9.0, 6.0, values)).faces.size(), 54U);
}

TEST(StepFacets, APrincesssCuletIsAnOctagonItsShareAcrossItsCorners) {
    // Its last chevrons, turned 10°, reach out 1 + tan 10° times as far on
    // each side's middle as at the corners (facets.hpp).
    ProportionValues values = standard_proportions(Cut::Princess).values();
    values.culet = 0.05;
    const Polyhedron polyhedron = facets(made_as(Cut::Princess, 7.0, 7.0, values));
    const double bottom = std::ranges::min(polyhedron.positions, {}, &Point3::z).z;
    const double corner = 0.05 * 7.0 / 2.0;
    std::size_t corners = 0;
    double reach = 0.0;
    for (const Point3& point : polyhedron.positions) {
        if (std::abs(point.z - bottom) < kTolerance) {
            ++corners;
            reach = std::max(reach, std::abs(point.x));
            if (std::abs(point.x) > kTolerance && std::abs(point.y) > kTolerance) {
                EXPECT_NEAR(std::abs(point.x), corner, kTolerance * 7.0);
                EXPECT_NEAR(std::abs(point.y), corner, kTolerance * 7.0);
            }
        }
    }
    EXPECT_EQ(corners, 8U);
    EXPECT_NEAR(reach, corner * (1.0 + std::tan(10.0 * std::numbers::pi / 180.0)),
                kTolerance * 7.0);
}

TEST(StepFacets, TheDepthsAreThoseGemsMdGives) {
    // An emerald 63.1 % of its width deep, inside Mervis Diamond's 60-65 %;
    // a princess 73.2 %, near StoneAlgo's commonest 72.7 % (gems.md).
    EXPECT_NEAR(depth_share(facets(made_as(Cut::Emerald, 7.0, 5.0)), 5.0), 0.6314, 0.0001);
    EXPECT_NEAR(depth_share(facets(made_as(Cut::Princess, 7.0, 7.0)), 7.0), 0.7319, 0.0001);
}

TEST(StepFacets, TheOutlineIsTheGirdlesSides) {
    for (const Cut cut : kStepCuts) {
        SCOPED_TRACE(facts(cut).key);
        const Gem gem = made_as(cut, 9.0, 9.0 / standard_ratio(cut));
        const Outline outline = girdle_outline(gem);
        const bool cornered = cut == Cut::Emerald || cut == Cut::Asscher;
        EXPECT_EQ(outline.points.size(), cornered ? 8U : 4U);
        EXPECT_GT(signed_area(outline), 0.0);
        EXPECT_TRUE(turns_left_only(outline));
        const Extent extent = extent_of(outline);
        EXPECT_NEAR(extent.length, 9.0, kTolerance);
        EXPECT_NEAR(extent.width, 9.0 / standard_ratio(cut), kTolerance);
        // Every point of the outline is a corner of the girdle.
        const Polyhedron polyhedron = facets(gem);
        const double half_girdle = gem.girdle_thickness().value() / 2.0;
        for (const Point2& point : outline.points) {
            EXPECT_TRUE(std::ranges::any_of(polyhedron.positions, [&](const Point3& each) {
                return std::hypot(each.x - point.x, each.y - point.y, each.z - half_girdle) <
                       kTolerance;
            }));
        }
    }
    // An emerald's corners are cut 0.14 widths along each side, an
    // asscher's 0.25 (facets.hpp).
    const Outline emerald = girdle_outline(made_as(Cut::Emerald, 7.0, 5.0));
    EXPECT_NEAR(emerald.points.at(1).y, 2.5 - (0.14 * 5.0), kTolerance);
    const Outline asscher = girdle_outline(made_as(Cut::Asscher, 6.0, 6.0));
    EXPECT_NEAR(asscher.points.at(1).y, 3.0 - (0.25 * 6.0), kTolerance);
}

TEST(StepFacets, TheSmallestAndLargestStonesAreWhole) {
    for (const Cut cut : kStepCuts) {
        const double longest = maximum_ratio(cut);
        for (const auto& [length, width] :
             {std::pair{GemSize::kMinimum, GemSize::kMinimum},
              std::pair{GemSize::kMinimum * longest, GemSize::kMinimum},
              std::pair{GemSize::kMaximum, GemSize::kMaximum},
              std::pair{GemSize::kMaximum, GemSize::kMaximum / longest}}) {
            SCOPED_TRACE(testing::Message() << facts(cut).key << " " << length << "x" << width);
            const Polyhedron polyhedron = facets(made_as(cut, length, width));
            expect_closed(polyhedron);
            expect_planar(polyhedron, length);
        }
    }
}

TEST(StepFacets, EveryCornerOfTheProportionRangesKeepsTheLayout) {
    const std::array<std::pair<double, double>, 5> ranges{{
        {Proportions::kStepTableMinimum, Proportions::kStepTableMaximum},
        {Proportions::kStepCrownAngleMinimum, Proportions::kStepCrownAngleMaximum},
        {Proportions::kStepPavilionAngleMinimum, Proportions::kStepPavilionAngleMaximum},
        {Proportions::kStepGirdleMinimum, Proportions::kStepGirdleMaximum},
        {0.0, Proportions::kCuletMaximum},
    }};
    for (const Cut cut : kStepCuts) {
        const std::size_t standard_faces =
            facets(made_as(cut, 8.0, 8.0 / standard_ratio(cut))).faces.size();
        for (unsigned corner = 0; corner < (1U << ranges.size()); ++corner) {
            std::array<double, 5> pick{};
            for (std::size_t index = 0; index < ranges.size(); ++index) {
                pick.at(index) = ((corner >> index) & 1U) != 0 ? ranges.at(index).second
                                                               : ranges.at(index).first;
            }
            const ProportionValues values{.table = pick.at(0),
                                          .crown_angle = Degrees{pick.at(1)},
                                          .pavilion_angle = Degrees{pick.at(2)},
                                          .girdle = pick.at(3),
                                          .star = 0.0,
                                          .lower_half = 0.0,
                                          .culet = pick.at(4)};
            SCOPED_TRACE(testing::Message() << facts(cut).key << " corner " << corner);
            const double width = 8.0 / maximum_ratio(cut);
            const Gem gem = made_as(cut, 8.0, width, values);
            const Polyhedron polyhedron = facets(gem);
            expect_closed(polyhedron);
            expect_planar(polyhedron, 8.0);
            const Extent extent = extent_of(polyhedron);
            EXPECT_NEAR(extent.length, 8.0, kTolerance * 8.0);
            EXPECT_NEAR(extent.width, width, kTolerance * 8.0);
            // Every facet kept, and a culet's flat as one more.
            EXPECT_EQ(polyhedron.faces.size(), standard_faces + (pick.at(4) > 0.0 ? 1U : 0U));
            if (cut != Cut::Princess) {
                EXPECT_EQ(count_steps(polyhedron, girdle_outline(gem)).astray, 0U);
            }
        }
    }
}

// --- Cabochons ---------------------------------------------------------------

TEST(Cabochons, TheDomeIsAsHighAsItsAngleSays) {
    const Gem gem = made_as(Cut::RoundCabochon, 8.0, 8.0);
    const std::optional<Dome> cap = dome(gem);
    ASSERT_TRUE(cap.has_value());
    // 70° at its edge: tan(35°) / 2 of its width, 0.35 (gem.hpp).
    EXPECT_NEAR(cap->height / cap->width, 0.3501, 1e-4);
    // The sphere passes through the base's edge and the pole.
    const double centre = cap->height - cap->radius;
    EXPECT_NEAR(std::hypot(4.0, centre), cap->radius, kTolerance);
    EXPECT_FALSE(dome(round(6.5)).has_value());
}

TEST(Cabochons, VolumeIsTheSphericalCaps) {
    // A half sphere, 90° at its edge: two thirds of π a³, a known volume.
    ProportionValues half = standard_proportions(Cut::RoundCabochon).values();
    half.crown_angle = Degrees{90.0};
    EXPECT_NEAR(volume(made_as(Cut::RoundCabochon, 8.0, 8.0, half)),
                2.0 / 3.0 * std::numbers::pi * 64.0, 1e-9);
    // The standard dome: π h (3 a² + h²) / 6, h = a tan 35°.
    const double height = 4.0 * std::tan(35.0 * std::numbers::pi / 180.0);
    const double cap = std::numbers::pi * height * ((3.0 * 16.0) + (height * height)) / 6.0;
    EXPECT_NEAR(volume(made_as(Cut::RoundCabochon, 8.0, 8.0)), cap, 1e-9);
    // An oval is the round of its width stretched along its length.
    const double round_of_width = volume(made_as(Cut::RoundCabochon, 6.0, 6.0));
    EXPECT_NEAR(volume(made_as(Cut::OvalCabochon, 8.0, 6.0)), round_of_width * 8.0 / 6.0, 1e-9);
    // And it weighs as its volume says.
    const Gem quartz = Gem::make(Cut::RoundCabochon, GemSize::diameter(Millimetres{8.0}).value(),
                                 GemMaterial::Quartz, Frame::world())
                           .value();
    EXPECT_NEAR(estimate_carat(quartz).value(), cap * 2.65 / 1000.0 * 5.0, 1e-9);
}

TEST(Cabochons, HaveNoFacetsAndABaseOnTheirCurve) {
    const Gem gem = made_as(Cut::OvalCabochon, 8.0, 6.0);
    EXPECT_TRUE(facets(gem).faces.empty());
    const Outline outline = girdle_outline(gem);
    ASSERT_EQ(outline.points.size(), 64U);
    EXPECT_GT(signed_area(outline), 0.0);
    EXPECT_TRUE(turns_left_only(outline));
    const Extent extent = extent_of(outline);
    EXPECT_NEAR(extent.length, 8.0, kTolerance);
    EXPECT_NEAR(extent.width, 6.0, kTolerance);
    for (const Point2& point : outline.points) {
        EXPECT_NEAR(std::pow(point.x / 4.0, 2.0) + std::pow(point.y / 3.0, 2.0), 1.0, kTolerance);
    }
}

}  // namespace
}  // namespace lilivy::core
