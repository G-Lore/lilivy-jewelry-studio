// SPDX-License-Identifier: GPL-3.0-or-later
// What `shape_from_mesh` asks of a mesh beside its shape: the boxes near a
// place, how often a shell winds round a point, the edges along a line, and
// the pairs of bodies one intersection measures.
#include "mesh_winding.hpp"

#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <numeric>
#include <random>
#include <span>
#include <stop_token>
#include <utility>
#include <vector>

#include "box_tree.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "manifold_mesh.hpp"
#include "mesh_rims.hpp"

namespace lilivy::geometry::detail {
namespace {

using core::Mesh;
using core::Point3;

/// A band about the z axis, a torus of radii `major` and `minor`, `around` by
/// `across` quads each split in two, wound outward, appended to `mesh`.
void add_band(Mesh& mesh, double major, double minor, std::uint32_t around, std::uint32_t across) {
    const auto first = static_cast<std::uint32_t>(mesh.positions.size());
    for (std::uint32_t one = 0; one < around; ++one) {
        for (std::uint32_t other = 0; other < across; ++other) {
            const double u = 2.0 * std::numbers::pi * one / around;
            const double v = 2.0 * std::numbers::pi * other / across;
            const double out = major + (minor * std::cos(v));
            mesh.positions.push_back(
                {.x = out * std::cos(u), .y = out * std::sin(u), .z = minor * std::sin(v)});
        }
    }
    const auto at = [&](std::uint32_t one, std::uint32_t other) {
        return first + ((one % around) * across) + (other % across);
    };
    for (std::uint32_t one = 0; one < around; ++one) {
        for (std::uint32_t other = 0; other < across; ++other) {
            mesh.triangles.push_back({at(one, other), at(one + 1, other), at(one + 1, other + 1)});
            mesh.triangles.push_back({at(one, other), at(one + 1, other + 1), at(one, other + 1)});
        }
    }
}

std::vector<std::uint32_t> all_of(const Mesh& mesh) {
    std::vector<std::uint32_t> all(mesh.triangles.size());
    std::ranges::iota(all, std::uint32_t{0});
    return all;
}

core::Aabb box_at(double x, double y, double side) {
    return {.min = {.x = x, .y = y, .z = 0.0}, .max = {.x = x + side, .y = y + side, .z = side}};
}

// The tree finds each box that meets another, the same as a look at every one.
TEST(BoxTree, FindsTheBoxesNearAPlace) {
    std::mt19937 random{7};  // NOLINT(cert-msc51-cpp): the same boxes each run.
    std::uniform_real_distribution<double> place{0.0, 20.0};
    std::vector<core::Aabb> boxes;
    for (int index = 0; index < 500; ++index) {
        boxes.push_back(box_at(place(random), place(random), 0.5));
    }
    const BoxTree tree{boxes};
    std::size_t looked_at = 0;
    for (int index = 0; index < 50; ++index) {
        const core::Aabb around = box_at(place(random), place(random), 1.0);
        std::vector<std::uint32_t> found;
        tree.near(around, [&](std::uint32_t item) {
            ++looked_at;
            if (BoxTree::meet(boxes.at(item), around)) {
                found.push_back(item);
            }
        });
        std::ranges::sort(found);
        std::vector<std::uint32_t> expected;
        for (std::uint32_t item = 0; item < boxes.size(); ++item) {
            if (BoxTree::meet(boxes.at(item), around)) {
                expected.push_back(item);
            }
        }
        EXPECT_EQ(found, expected);
    }
    EXPECT_LT(looked_at, 50U * boxes.size() / 4U) << "most boxes were looked at";
    BoxTree{std::span<const core::Aabb>{}}.near(box_at(0.0, 0.0, 1.0),
                                                [](std::uint32_t /*item*/) { FAIL(); });
}

// Taking far triangles together keeps the count: near 1 in the band's tube, 0
// in its hole and outside, whichever way it winds, up to a micron from it.
TEST(MeshWinding, CountsTheTurnsRoundAPoint) {
    constexpr double kMajor = 9.0;
    constexpr double kMinor = 1.5;
    Mesh band;
    add_band(band, kMajor, kMinor, 60, 24);
    Mesh inward = band;
    for (auto& triangle : inward.triangles) {
        std::swap(triangle[1], triangle[2]);
    }
    const std::vector<std::uint32_t> shell = all_of(band);
    const WindingNumber out{band, shell};
    const WindingNumber in{inward, shell};
    double worst = 0.0;
    std::mt19937 random{11};  // NOLINT(cert-msc51-cpp): the same points each run.
    std::uniform_real_distribution<double> place{-12.0, 12.0};
    std::size_t inside = 0;
    for (int index = 0; index < 4000; ++index) {
        const gp_Pnt eye{place(random), place(random), place(random) / 6.0};
        const double from_tube = std::hypot(std::hypot(eye.X(), eye.Y()) - kMajor, eye.Z());
        // The band is flat-sided: between its flats and its round it is neither.
        if (from_tube > kMinor * 0.98 && from_tube < kMinor * 1.02) {
            continue;
        }
        const double turns = from_tube < kMinor ? 1.0 : 0.0;
        inside += from_tube < kMinor ? 1U : 0U;
        worst = std::max({worst, std::abs(out.at(eye) - turns), std::abs(in.at(eye) + turns)});
    }
    EXPECT_GT(inside, 300U);
    EXPECT_LT(worst, 0.05);
    // A micron to each side of every triangle.
    worst = 0.0;
    for (const auto& [a, b, c] : band.triangles) {
        const auto corner = [&band](std::uint32_t index) {
            const Point3& at = band.positions.at(index);
            return gp_Pnt{at.x, at.y, at.z};
        };
        const gp_Vec normal = gp_Vec{corner(a), corner(b)}.Crossed(gp_Vec{corner(a), corner(c)});
        const gp_Pnt middle{(corner(a).XYZ() + corner(b).XYZ() + corner(c).XYZ()) / 3.0};
        const gp_Vec step = normal.Normalized() * 1e-3;
        worst = std::max({worst, std::abs(out.at(middle.Translated(-step)) - 1.0),
                          std::abs(out.at(middle.Translated(step)))});
    }
    EXPECT_LT(worst, 0.05);
}

// One triangle turned in a shell is turned back, and no other, whichever it
// is; a shell even both ways is left as its first triangle winds.
TEST(MeshWinding, TurnsTheFewerOfAShell) {
    Mesh band;
    add_band(band, 9.0, 1.5, 12, 6);
    const std::vector<std::vector<std::uint32_t>> shells{all_of(band)};
    for (const std::size_t number : {std::size_t{0}, std::size_t{70}, band.triangles.size() - 1}) {
        Mesh one = band;
        std::swap(one.triangles[number][1], one.triangles[number][2]);
        EXPECT_EQ(wind_one_way(one, shells), 1U);
        EXPECT_EQ(one.triangles, band.triangles);
    }
    Mesh half = band;
    for (std::size_t number = 1; number < half.triangles.size(); number += 2) {
        std::swap(half.triangles[number][1], half.triangles[number][2]);
    }
    EXPECT_EQ(wind_one_way(half, shells), band.triangles.size() / 2);
    EXPECT_EQ(half.triangles, band.triangles);
    EXPECT_EQ(wind_one_way(band, shells), 0U);

    // The projective plane on six corners: no turning makes it wind one way.
    Mesh one_sided{.positions = std::vector<Point3>(6),
                   .normals = {},
                   .triangles = {{0, 1, 2},
                                 {0, 2, 3},
                                 {0, 3, 4},
                                 {0, 4, 5},
                                 {0, 5, 1},
                                 {1, 2, 4},
                                 {2, 3, 5},
                                 {3, 4, 1},
                                 {4, 5, 2},
                                 {5, 1, 3}}};
    const Mesh before = one_sided;
    const std::vector<std::vector<std::uint32_t>> only{all_of(before)};
    EXPECT_EQ(wind_one_way(one_sided, only), 0U);
    EXPECT_EQ(one_sided.triangles, before.triangles);
}

/// A mesh of triangles with no corner in common, each from `from` to `to`, and
/// out to a third corner of its own.
Mesh flaps(const std::vector<std::array<Point3, 2>>& edges) {
    Mesh mesh;
    for (const auto& [from, to] : edges) {
        const auto first = static_cast<std::uint32_t>(mesh.positions.size());
        mesh.positions.insert(mesh.positions.end(),
                              {from, to, {.x = 5.0 * first, .y = 50.0, .z = 30.0}});
        mesh.triangles.push_back({first, first + 1, first + 2});
    }
    return mesh;
}

// Edges count where they run together over some length: not where they only
// cross, or meet end to end, or spread from one corner.
TEST(MeshRims, CountsTheEdgesAlongALine) {
    const auto on_x = [](double from, double to) {
        return std::array{Point3{.x = from, .y = 0.0, .z = 0.0},
                          Point3{.x = to, .y = 0.0, .z = 0.0}};
    };
    const auto most = [](const Mesh& mesh) {
        return most_along_a_line(mesh, 100, Interrupt::never());
    };
    EXPECT_EQ(most(Mesh{}), 0U);
    EXPECT_EQ(most(flaps({on_x(0.0, 10.0)})), 1U);
    // Any two share a stretch, whichever way each runs; the three share one.
    EXPECT_EQ(most(flaps({on_x(0.0, 6.0), on_x(10.0, 4.0), on_x(5.0, 20.0)})), 3U);
    // The stretch these two share starts, either way, where one of them ends.
    EXPECT_EQ(most(flaps({on_x(0.0, 5.0), on_x(10.0, 3.0)})), 2U);
    // The last shares one with each of the others, which do not meet.
    EXPECT_EQ(most(flaps({on_x(0.0, 4.0), on_x(10.0, 6.0), on_x(3.0, 7.0)})), 2U);
    EXPECT_EQ(most(flaps({on_x(0.0, 4.0), on_x(4.0, 8.0)})), 1U) << "end to end";
    std::vector<std::array<Point3, 2>> star;
    for (int ray = 0; ray < 20; ++ray) {
        const double angle = std::numbers::pi * ray / 20.0;
        const Point3 tip{.x = 8.0 * std::cos(angle), .y = 8.0 * std::sin(angle), .z = 0.0};
        star.push_back({Point3{.x = -tip.x, .y = -tip.y, .z = 0.0}, tip});
    }
    EXPECT_EQ(most(flaps(star)), 1U) << "crossing at one point";
    for (auto& ray : star) {
        ray[0] = Point3{.x = 0.0, .y = 0.0, .z = 0.0};
    }
    EXPECT_EQ(most(flaps(star)), 1U) << "spread from one corner";

    std::stop_source stop;
    stop.request_stop();
    EXPECT_LE(most_along_a_line(flaps({on_x(0.0, 6.0), on_x(1.0, 6.0)}), 100,
                                Interrupt{stop.get_token()}),
              1U);
}

// A ring and the stones on it are measured in a few intersections, not one
// for each stone, and each stone is told its own volume.
TEST(ManifoldMesh, MeasuresManyStonesInFewIntersections) {
    constexpr double kMajor = 9.0;
    constexpr double kMinor = 1.5;
    constexpr std::size_t kStones = 60;
    std::vector<Mesh> bodies(kStones + 1);
    std::vector<std::array<std::size_t, 2>> pairs;
    for (std::size_t stone = 0; stone < kStones; ++stone) {
        // Each further out than the one before, and so sunk less; the last is
        // in the first's place, but for a little, and shares a volume with it.
        const double angle = stone + 1 == kStones
                                 ? 0.02
                                 : 2.0 * std::numbers::pi * static_cast<double>(stone) / kStones;
        const double out = kMajor + kMinor + (0.004 * static_cast<double>(stone));
        Mesh& made = bodies.at(stone);
        add_band(made, 0.2, 0.15, 8, 6);
        for (Point3& point : made.positions) {
            point.x += out * std::cos(angle);
            point.y += out * std::sin(angle);
        }
        pairs.push_back({stone, kStones});
    }
    add_band(bodies.back(), kMajor, kMinor, 48, 16);
    std::vector<core::Aabb> boxes;
    for (const Mesh& body : bodies) {
        boxes.push_back(core::bounds(body).value());
    }
    const std::vector<Batch> batches = batches_of(pairs, boxes);
    EXPECT_LE(batches.size(), 3U);
    std::size_t asked = 0;
    for (const Batch& batch : batches) {
        EXPECT_EQ(batch.body, kStones);
        ASSERT_EQ(batch.others.size(), batch.places.size());
        for (std::size_t at = 0; at < batch.others.size(); ++at) {
            EXPECT_EQ(pairs.at(batch.places.at(at))[0], batch.others.at(at));
            ++asked;
        }
    }
    EXPECT_EQ(asked, pairs.size());

    const auto together = shared_volumes(bodies, pairs, Interrupt::never());
    ASSERT_TRUE(together.has_value()) << together.error().message.text();
    std::size_t sunk = 0;
    for (std::size_t at = 0; at < pairs.size(); ++at) {
        const auto alone =
            shared_volumes(bodies, std::span{pairs}.subspan(at, 1), Interrupt::never());
        ASSERT_TRUE(alone.has_value());
        // To what the mesh library rounds within its tolerance.
        EXPECT_NEAR(together->at(at), alone->front(), 1e-5) << "stone " << at;
        sunk += alone->front() > 1e-3 ? 1U : 0U;
    }
    EXPECT_GT(sunk, kStones / 2);
}

}  // namespace
}  // namespace lilivy::geometry::detail
