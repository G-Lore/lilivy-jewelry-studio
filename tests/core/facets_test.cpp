// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/facets.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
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

ProportionValues standard_values() {
    return standard_proportions(Cut::RoundBrilliant).value().values();
}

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

}  // namespace
}  // namespace lilivy::core
