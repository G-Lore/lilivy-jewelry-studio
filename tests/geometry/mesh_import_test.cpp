// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/mesh_import.hpp"

#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <numbers>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Mesh;
using core::Point3;

constexpr double kSide = 10.0;
// Volumes agree with their formulas to this, relative to the volume.
constexpr double kRelative = 1e-6;

/// The triangles of an axis-aligned cube of side `side` from `corner`,
/// wound outward, appended to `mesh`, with positions of its own.
void add_cube(Mesh& mesh, Point3 corner, double side) {
    const auto first = static_cast<std::uint32_t>(mesh.positions.size());
    for (std::uint32_t index = 0; index < 8; ++index) {
        mesh.positions.push_back(Point3{.x = corner.x + ((index & 1U) != 0 ? side : 0.0),
                                        .y = corner.y + ((index & 2U) != 0 ? side : 0.0),
                                        .z = corner.z + ((index & 4U) != 0 ? side : 0.0)});
    }
    // Corner bits: x = 1, y = 2, z = 4. Two triangles per face, each wound
    // counter-clockwise seen from outside.
    constexpr std::array<std::array<std::uint32_t, 3>, 12> kTriangles{{{0, 2, 3},
                                                                       {0, 3, 1},
                                                                       {4, 5, 7},
                                                                       {4, 7, 6},
                                                                       {0, 1, 5},
                                                                       {0, 5, 4},
                                                                       {2, 6, 7},
                                                                       {2, 7, 3},
                                                                       {0, 4, 6},
                                                                       {0, 6, 2},
                                                                       {1, 3, 7},
                                                                       {1, 7, 5}}};
    for (const auto& [a, b, c] : kTriangles) {
        mesh.triangles.push_back({first + a, first + b, first + c});
    }
}

/// `add_cube`, wound inward: the triangles of a cavity.
void add_inward_cube(Mesh& mesh, Point3 corner, double side) {
    const std::size_t first = mesh.triangles.size();
    add_cube(mesh, corner, side);
    for (std::size_t at = first; at < mesh.triangles.size(); ++at) {
        std::swap(mesh.triangles[at][1], mesh.triangles[at][2]);
    }
}

Mesh cube_at(Point3 corner) {
    Mesh mesh;
    add_cube(mesh, corner, kSide);
    return mesh;
}

/// A sphere of radius `radius` about the origin: `rings` bands from pole to
/// pole, `segments` around, its poles single positions, wound outward.
Mesh sphere(double radius, std::uint32_t rings, std::uint32_t segments) {
    Mesh mesh;
    mesh.positions.push_back(Point3{.x = 0.0, .y = 0.0, .z = radius});
    for (std::uint32_t ring = 1; ring < rings; ++ring) {
        const double polar = std::numbers::pi * ring / rings;
        for (std::uint32_t segment = 0; segment < segments; ++segment) {
            const double around = 2.0 * std::numbers::pi * segment / segments;
            mesh.positions.push_back(Point3{.x = radius * std::sin(polar) * std::cos(around),
                                            .y = radius * std::sin(polar) * std::sin(around),
                                            .z = radius * std::cos(polar)});
        }
    }
    mesh.positions.push_back(Point3{.x = 0.0, .y = 0.0, .z = -radius});
    const auto at = [segments](std::uint32_t ring, std::uint32_t segment) {
        return 1 + ((ring - 1) * segments) + (segment % segments);
    };
    const auto south = static_cast<std::uint32_t>(mesh.positions.size() - 1);
    for (std::uint32_t segment = 0; segment < segments; ++segment) {
        mesh.triangles.push_back({0, at(1, segment), at(1, segment + 1)});
        for (std::uint32_t ring = 1; ring + 1 < rings; ++ring) {
            mesh.triangles.push_back(
                {at(ring, segment), at(ring + 1, segment), at(ring + 1, segment + 1)});
            mesh.triangles.push_back(
                {at(ring, segment), at(ring + 1, segment + 1), at(ring, segment + 1)});
        }
        mesh.triangles.push_back({south, at(rings - 1, segment + 1), at(rings - 1, segment)});
    }
    return mesh;
}

std::expected<MeshShape, GeometryError> imported(const Mesh& mesh, MeshImportOptions options = {}) {
    return shape_from_mesh(mesh, lilivy::core::Message::verbatim("test.stl"), options,
                           Interrupt::never());
}

double volume_of(const Shape& shape) {
    const auto enclosed = volume(shape);
    EXPECT_TRUE(enclosed.has_value()) << enclosed.error().message.text();
    return enclosed.value_or(0.0);
}

std::size_t count(const Shape& shape, TopAbs_ShapeEnum kind) {
    std::size_t found = 0;
    for (TopExp_Explorer each{detail::ShapeAccess::occt(shape), kind}; each.More(); each.Next()) {
        ++found;
    }
    return found;
}

// A closed mesh is built directly: no sewing, and one valid solid. (Kept
// small: under Valgrind each triangle costs the kernel's check about as
// much as the import takes in a debug build for a hundred.)
TEST(MeshImport, AClosedSphereIsBuiltWithoutSewing) {
    constexpr std::uint32_t kRings = 16;
    constexpr std::uint32_t kSegments = 32;
    const Mesh ball = sphere(kSide, kRings, kSegments);
    const auto read = imported(ball);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_FALSE(read->report.sewn);
    EXPECT_EQ(read->report.triangles, ball.triangles.size());
    EXPECT_EQ(read->report.dropped, 0U);
    EXPECT_EQ(read->report.shells, 1U);
    EXPECT_EQ(read->report.boundary_edges, 0U);
    EXPECT_TRUE(is_solids(read->shape));
    EXPECT_EQ(solid_count(read->shape), 1U);
    EXPECT_NEAR(volume_of(read->shape), core::volume(ball), core::volume(ball) * kRelative);
}

TEST(MeshImport, OverlappingCubesAreUnited) {
    Mesh pair = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    add_cube(pair, Point3{.x = kSide / 2.0, .y = 0.0, .z = 0.0}, kSide);
    const auto read = imported(pair);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.shells, 2U);
    EXPECT_EQ(read->report.united, 1U);
    EXPECT_FALSE(read->report.sewn);
    EXPECT_EQ(solid_count(read->shape), 1U);
    constexpr double kUnion = 1.5 * kSide * kSide * kSide;
    EXPECT_NEAR(volume_of(read->shape), kUnion, kUnion * kRelative);

    // Kept apart when asked: two solids sharing a volume.
    const auto apart = imported(pair, MeshImportOptions{.unite_overlaps = false});
    ASSERT_TRUE(apart.has_value()) << apart.error().message.text();
    EXPECT_EQ(apart->report.united, 0U);
    EXPECT_EQ(solid_count(apart->shape), 2U);
}

TEST(MeshImport, DisjointCubesStayTwoSolids) {
    Mesh pair = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    add_cube(pair, Point3{.x = 2.0 * kSide, .y = 0.0, .z = 0.0}, kSide);
    const auto read = imported(pair);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.shells, 2U);
    EXPECT_EQ(read->report.united, 0U);
    EXPECT_EQ(solid_count(read->shape), 2U);
    const double both = 2.0 * kSide * kSide * kSide;
    EXPECT_NEAR(volume_of(read->shape), both, both * kRelative);
}

// Cubes face to face share no volume: their boxes meet, the union is
// tried, and they stay two solids. (Offset, so that welding joins no edge
// of one to the other's: two closed shells sharing an edge are refused.)
TEST(MeshImport, CubesFaceToFaceStayTwoSolids) {
    Mesh pair = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    add_cube(pair, Point3{.x = kSide, .y = 2.0, .z = 2.0}, kSide);
    const auto read = imported(pair);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.united, 0U);
    EXPECT_EQ(solid_count(read->shape), 2U);
}

TEST(MeshImport, AShellWoundInwardIsACavity) {
    constexpr double kInner = 6.0;
    Mesh hollow = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    Mesh inner;
    add_cube(inner, Point3{.x = 2.0, .y = 2.0, .z = 2.0}, kInner);
    const auto first = static_cast<std::uint32_t>(hollow.positions.size());
    hollow.positions.insert(hollow.positions.end(), inner.positions.begin(), inner.positions.end());
    for (const auto& [a, b, c] : inner.triangles) {
        hollow.triangles.push_back({first + a, first + c, first + b});
    }
    const auto read = imported(hollow);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.shells, 2U);
    EXPECT_EQ(solid_count(read->shape), 1U);
    EXPECT_EQ(count(read->shape, TopAbs_SHELL), 2U);
    const double held = (kSide * kSide * kSide) - (kInner * kInner * kInner);
    EXPECT_NEAR(volume_of(read->shape), held, held * kRelative);
}

// A shell wound inward with none around it is turned outward, as sewing
// turned it.
TEST(MeshImport, AnInsideOutShellIsTurnedOutward) {
    Mesh turned = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    for (auto& triangle : turned.triangles) {
        std::swap(triangle[1], triangle[2]);
    }
    const auto read = imported(turned);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(solid_count(read->shape), 1U);
    const double held = kSide * kSide * kSide;
    EXPECT_NEAR(volume_of(read->shape), held, held * kRelative);
    // `volume` is never negative; the kernel's own sign says which way the
    // solid faces: an inside-out one encloses a negative volume.
    GProp_GProps properties;
    BRepGProp::VolumeProperties(detail::ShapeAccess::occt(read->shape), properties);
    EXPECT_NEAR(properties.Mass(), held, held * kRelative);
}

// A solid in a cavity of another (a rattle) is kept: the cavity is taken
// out of its own body only.
TEST(MeshImport, ASolidInsideACavityIsKept) {
    Mesh rattle = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    add_inward_cube(rattle, Point3{.x = 2.0, .y = 2.0, .z = 2.0}, 6.0);
    add_cube(rattle, Point3{.x = 4.0, .y = 4.0, .z = 4.0}, 2.0);
    const auto read = imported(rattle);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.shells, 3U);
    EXPECT_EQ(read->report.united, 0U);
    EXPECT_EQ(solid_count(read->shape), 2U);
    constexpr double kHeld = 1000.0 - 216.0 + 8.0;
    EXPECT_NEAR(volume_of(read->shape), kHeld, kHeld * kRelative);
}

// A hollow body with every triangle wound the other way is turned over
// whole: its outside outward, its cavity still a cavity.
TEST(MeshImport, AnInsideOutHollowBodyIsTurnedOverWhole) {
    Mesh hollow;
    add_inward_cube(hollow, Point3{.x = 0.0, .y = 0.0, .z = 0.0}, kSide);
    add_cube(hollow, Point3{.x = 2.0, .y = 2.0, .z = 2.0}, 6.0);
    const auto read = imported(hollow);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(solid_count(read->shape), 1U);
    EXPECT_EQ(count(read->shape, TopAbs_SHELL), 2U);
    constexpr double kHeld = 1000.0 - 216.0;
    EXPECT_NEAR(volume_of(read->shape), kHeld, kHeld * kRelative);
    GProp_GProps properties;
    BRepGProp::VolumeProperties(detail::ShapeAccess::occt(read->shape), properties);
    EXPECT_NEAR(properties.Mass(), kHeld, kHeld * kRelative);
}

// Overlap is decided pair by pair: two cubes that only touch stay apart
// while another pair of the mesh overlaps and is united.
TEST(MeshImport, TouchingCubesStayApartWhileAnotherPairIsUnited) {
    Mesh cubes = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    add_cube(cubes, Point3{.x = kSide, .y = 2.0, .z = 2.0}, kSide);
    add_cube(cubes, Point3{.x = 5.0 * kSide, .y = 0.0, .z = 0.0}, kSide);
    add_cube(cubes, Point3{.x = 5.5 * kSide, .y = 0.0, .z = 0.0}, kSide);
    const auto read = imported(cubes);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.united, 1U);
    EXPECT_EQ(solid_count(read->shape), 3U);
    constexpr double kHeld = 1000.0 + 1000.0 + 1500.0;
    EXPECT_NEAR(volume_of(read->shape), kHeld, kHeld * kRelative);
}

// The skin that tells an overlap from rounding is the pair's own: a large
// body elsewhere in the mesh does not hide a small overlap.
TEST(MeshImport, ASmallOverlapIsUnitedBesideALargeBody) {
    constexpr double kLarge = 100.0;
    Mesh cubes;
    add_cube(cubes, Point3{.x = 2.0 * kLarge, .y = 0.0, .z = 0.0}, kLarge);
    add_cube(cubes, Point3{.x = 0.0, .y = 0.0, .z = 0.0}, 1.0);
    add_cube(cubes, Point3{.x = 0.5, .y = 0.0, .z = 0.0}, 1.0);
    const auto read = imported(cubes);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.united, 1U);
    EXPECT_EQ(solid_count(read->shape), 2U);
    constexpr double kHeld = (kLarge * kLarge * kLarge) + 1.5;
    EXPECT_NEAR(volume_of(read->shape), kHeld, kHeld * kRelative);
}

// A cavity is inside a shell only if all of it is: a small cube across the
// cavity's wall, around one point of the cavity, does not take it.
TEST(MeshImport, ABodyAcrossACavityWallDoesNotTakeTheCavity) {
    Mesh hollow = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    add_inward_cube(hollow, Point3{.x = 2.0, .y = 2.0, .z = 2.0}, 6.0);
    // Around (4, 6, 2), the centroid of the cavity's first triangle.
    add_cube(hollow, Point3{.x = 3.0, .y = 5.0, .z = 0.5}, 2.0);
    const auto apart = imported(hollow, MeshImportOptions{.unite_overlaps = false});
    ASSERT_TRUE(apart.has_value()) << apart.error().message.text();
    std::vector<double> volumes;
    for (TopExp_Explorer each{detail::ShapeAccess::occt(apart->shape), TopAbs_SOLID}; each.More();
         each.Next()) {
        GProp_GProps properties;
        BRepGProp::VolumeProperties(each.Current(), properties);
        volumes.push_back(properties.Mass());
    }
    std::ranges::sort(volumes);
    ASSERT_EQ(volumes.size(), 2U);
    EXPECT_NEAR(volumes[0], 8.0, 8.0 * kRelative);
    EXPECT_NEAR(volumes[1], 784.0, 784.0 * kRelative);

    // United, the cube fills the part of the cavity it reaches into.
    const auto read = imported(hollow);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.united, 1U);
    EXPECT_EQ(solid_count(read->shape), 1U);
    constexpr double kHeld = 784.0 + 2.0;
    EXPECT_NEAR(volume_of(read->shape), kHeld, kHeld * kRelative);
}

// A hollow part wound inside out inside a cavity of a part wound right is
// turned over whole, as a file wound inside out whole is.
TEST(MeshImport, AnInsideOutHollowBodyInACavityIsTurnedOverWhole) {
    Mesh nest;
    add_cube(nest, Point3{.x = 0.0, .y = 0.0, .z = 0.0}, 30.0);
    add_inward_cube(nest, Point3{.x = 2.0, .y = 2.0, .z = 2.0}, 26.0);
    add_inward_cube(nest, Point3{.x = 5.0, .y = 5.0, .z = 5.0}, kSide);
    add_cube(nest, Point3{.x = 7.0, .y = 7.0, .z = 7.0}, 6.0);
    const auto read = imported(nest);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.united, 0U);
    EXPECT_EQ(solid_count(read->shape), 2U);
    EXPECT_EQ(count(read->shape, TopAbs_SHELL), 4U);
    constexpr double kHeld = (27'000.0 - 17'576.0) + (1000.0 - 216.0);
    EXPECT_NEAR(volume_of(read->shape), kHeld, kHeld * kRelative);
}

/// A prism of height `kSide` over an L, (0, 0) to (10, 10) with the
/// square (4, 4) to (10, 10) cut away, wound outward: a closed shell that
/// is not convex.
Mesh l_prism() {
    constexpr std::array<std::array<double, 2>, 6> kOutline{
        {{0.0, 0.0}, {10.0, 0.0}, {10.0, 4.0}, {4.0, 4.0}, {4.0, 10.0}, {0.0, 10.0}}};
    Mesh mesh;
    for (const double z : {0.0, kSide}) {
        for (const auto& [x, y] : kOutline) {
            mesh.positions.push_back(Point3{.x = x, .y = y, .z = z});
        }
    }
    constexpr std::uint32_t kTop = 6;
    // The L is star-shaped from its corner 0: a fan from it covers it.
    for (std::uint32_t corner = 1; corner + 1 < kTop; ++corner) {
        mesh.triangles.push_back({0, corner + 1, corner});
        mesh.triangles.push_back({kTop, kTop + corner, kTop + corner + 1});
    }
    for (std::uint32_t corner = 0; corner < kTop; ++corner) {
        const std::uint32_t next = (corner + 1) % kTop;
        mesh.triangles.push_back({corner, next, kTop + next});
        mesh.triangles.push_back({corner, kTop + next, kTop + corner});
    }
    return mesh;
}

// A shell inside a shell that is not convex, within its box, and partly
// inside it: crossing its inner wall, it is not a cavity of it, although
// its first triangle's centroid is inside.
TEST(MeshImport, AShellAcrossTheWallOfAnLIsNotItsCavity) {
    Mesh crossing = l_prism();
    ASSERT_NEAR(core::volume(crossing), 640.0, 640.0 * kRelative);
    add_inward_cube(crossing, Point3{.x = 3.0, .y = 3.0, .z = 3.0}, 2.0);
    const auto apart = imported(crossing, MeshImportOptions{.unite_overlaps = false});
    ASSERT_TRUE(apart.has_value()) << apart.error().message.text();
    std::vector<double> volumes;
    for (TopExp_Explorer each{detail::ShapeAccess::occt(apart->shape), TopAbs_SOLID}; each.More();
         each.Next()) {
        GProp_GProps properties;
        BRepGProp::VolumeProperties(each.Current(), properties);
        volumes.push_back(properties.Mass());
    }
    std::ranges::sort(volumes);
    ASSERT_EQ(volumes.size(), 2U);
    EXPECT_NEAR(volumes[0], 8.0, 8.0 * kRelative);
    EXPECT_NEAR(volumes[1], 640.0, 640.0 * kRelative);
}

// A part resting on a cavity's floor is inside the cavity, although the
// centroids of its bottom triangles lie on the floor: wound inside out, it
// is turned over and kept a solid of its own.
TEST(MeshImport, AnInsideOutPartOnACavityFloorIsTurnedOutward) {
    Mesh hollow = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    add_inward_cube(hollow, Point3{.x = 2.0, .y = 2.0, .z = 2.0}, 6.0);
    add_inward_cube(hollow, Point3{.x = 4.0, .y = 4.0, .z = 2.0}, 2.0);
    const auto read = imported(hollow);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.united, 0U);
    EXPECT_EQ(solid_count(read->shape), 2U);
    constexpr double kHeld = 784.0 + 8.0;
    EXPECT_NEAR(volume_of(read->shape), kHeld, kHeld * kRelative);
}

// Triangles wound against the rest of their closed shell are turned, whatever
// the shell is: a body, an inside-out one, a cavity. Most of a shell says
// which way it winds (#146).
TEST(MeshImport, TrianglesWoundAgainstTheirShellAreTurned) {
    Mesh part = cube_at(Point3{.x = 2.0 * kSide, .y = 0.0, .z = 0.0});
    add_cube(part, Point3{.x = 0.0, .y = 0.0, .z = 0.0}, kSide);
    add_inward_cube(part, Point3{.x = 2.0, .y = 2.0, .z = 2.0}, 6.0);
    add_inward_cube(part, Point3{.x = 4.0 * kSide, .y = 0.0, .z = 0.0}, kSide);
    // The first triangle of each of the last three cubes, and three more of
    // the last: five of its twelve would still be the fewer.
    for (const std::size_t number : {12U, 24U, 36U, 39U, 41U, 46U}) {
        std::swap(part.triangles[number][1], part.triangles[number][2]);
    }
    const auto read = imported(part);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.turned, 6U);
    EXPECT_EQ(read->report.shells, 4U);
    EXPECT_FALSE(read->report.sewn);
    EXPECT_EQ(solid_count(read->shape), 3U);
    constexpr double kHeld = 1000.0 + (1000.0 - 216.0) + 1000.0;
    EXPECT_NEAR(volume_of(read->shape), kHeld, kHeld * kRelative);
    GProp_GProps properties;
    BRepGProp::VolumeProperties(detail::ShapeAccess::occt(read->shape), properties);
    EXPECT_NEAR(properties.Mass(), kHeld, kHeld * kRelative);
}

// The projective plane on six corners: closed, each edge of two triangles,
// and one-sided, so no turning makes it wind one way. It is refused, by its
// number, beside a cube that is not.
TEST(MeshImport, AClosedSurfaceWithOneSideIsRefused) {
    Mesh pair = cube_at(Point3{.x = 20.0, .y = 0.0, .z = 0.0});
    const auto first = static_cast<std::uint32_t>(pair.positions.size());
    for (const auto& [x, y, z] : std::array<std::array<double, 3>, 6>{{{0.0, 0.0, 0.0},
                                                                       {5.0, 0.0, 1.0},
                                                                       {1.0, 6.0, 2.0},
                                                                       {2.0, 1.0, 7.0},
                                                                       {6.0, 5.0, 3.0},
                                                                       {4.0, 2.0, 8.0}}}) {
        pair.positions.push_back(Point3{.x = x, .y = y, .z = z});
    }
    for (const auto& [a, b, c] : std::array<std::array<std::uint32_t, 3>, 10>{{{0, 1, 2},
                                                                               {0, 2, 3},
                                                                               {0, 3, 4},
                                                                               {0, 4, 5},
                                                                               {0, 5, 1},
                                                                               {1, 2, 4},
                                                                               {2, 3, 5},
                                                                               {3, 4, 1},
                                                                               {4, 5, 2},
                                                                               {5, 1, 3}}}) {
        pair.triangles.push_back({first + a, first + b, first + c});
    }
    const core::MeshClosure closure = core::mesh_closure(pair);
    ASSERT_EQ(closure.boundary_edges + closure.non_manifold_edges, 0U);
    const auto read = imported(pair);
    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().kind, GeometryErrorKind::InvalidArgument);
    EXPECT_NE(read.error().message.text().find("test.stl: shell 2 of 2"), std::string::npos)
        << read.error().message.text();
}

/// `count` triangles, each moved `step` mm from the one before along a side,
/// so that all but its ends are open edges on one line.
Mesh slid(std::uint32_t count, double step) {
    Mesh mesh;
    for (std::uint32_t index = 0; index < count; ++index) {
        const double at = step * index;
        mesh.positions.push_back(Point3{.x = at, .y = 0.0, .z = 0.0});
        mesh.positions.push_back(Point3{.x = at + kSide, .y = 0.0, .z = 0.0});
        mesh.positions.push_back(Point3{.x = at, .y = kSide, .z = 0.0});
        mesh.triangles.push_back({3 * index, (3 * index) + 1, (3 * index) + 2});
    }
    return mesh;
}

// Sewing tries the open edges that could be one against each other in every
// order: twenty along a line do not end. More than ten are refused before
// it starts, and as many as that are sewn (#148).
TEST(MeshImport, ManyOpenEdgesAlongOneLineAreRefused) {
    // Nearer than the tolerance, copies are met before; further, they are not.
    for (const double step : {0.0006, 0.0012, 0.01}) {
        const auto read = imported(slid(400, step));
        ASSERT_FALSE(read.has_value()) << step;
        EXPECT_EQ(read.error().kind, GeometryErrorKind::InvalidArgument);
        EXPECT_NE(read.error().message.text().find("more than 10 of its open edges run along one"),
                  std::string::npos)
            << read.error().message.text();
    }
    const auto few = imported(slid(kMostSewnAlongALine, 0.01));
    ASSERT_TRUE(few.has_value()) << few.error().message.text();
    EXPECT_TRUE(few->report.sewn);
}

TEST(MeshImport, FiveFacesOfACubeAreAnOpenShell) {
    Mesh box = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    box.triangles.resize(box.triangles.size() - 2);
    const auto read = imported(box);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.boundary_edges, 4U);
    EXPECT_EQ(read->report.shells, 1U);
    EXPECT_TRUE(read->report.sewn);
    EXPECT_FALSE(is_solids(read->shape));
    EXPECT_EQ(count(read->shape, TopAbs_SHELL), 1U);
    EXPECT_EQ(count(read->shape, TopAbs_FACE), 10U);
}

// Positions of their own for each triangle are welded; a copy of a
// triangle and one with no area are left out and counted.
TEST(MeshImport, TrianglesWithNoAreaOrMetBeforeAreDropped) {
    const Mesh box = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    Mesh loose;
    for (const auto& [a, b, c] : box.triangles) {
        const auto first = static_cast<std::uint32_t>(loose.positions.size());
        for (const std::uint32_t corner : {a, b, c}) {
            loose.positions.push_back(box.positions.at(corner));
        }
        loose.triangles.push_back({first, first + 1, first + 2});
    }
    loose.triangles.push_back(loose.triangles.front());
    const auto first = static_cast<std::uint32_t>(loose.positions.size());
    loose.positions.push_back(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    loose.positions.push_back(Point3{.x = kSide, .y = 0.0, .z = 0.0});
    loose.positions.push_back(Point3{.x = kSide / 2.0, .y = 0.0, .z = 0.0});
    loose.triangles.push_back({first, first + 1, first + 2});
    const auto read = imported(loose);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.triangles, 14U);
    EXPECT_EQ(read->report.dropped, 2U);
    EXPECT_FALSE(read->report.sewn);
    EXPECT_EQ(solid_count(read->shape), 1U);
}

TEST(MeshImport, MalformedMeshesAreRefused) {
    const auto refused = [](const Mesh& mesh) {
        const auto read = imported(mesh);
        ASSERT_FALSE(read.has_value());
        EXPECT_EQ(read.error().kind, GeometryErrorKind::InvalidArgument);
        EXPECT_TRUE(read.error().message.text().starts_with("test.stl: "))
            << read.error().message.text();
    };
    refused(Mesh{});
    Mesh past = cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0});
    past.triangles.push_back({0, 1, 99});
    refused(past);
    Mesh far = cube_at(Point3{.x = 1e9, .y = 0.0, .z = 0.0});
    refused(far);
    Mesh flat;
    flat.positions = {Point3{.x = 0.0, .y = 0.0, .z = 0.0}, Point3{.x = 1.0, .y = 0.0, .z = 0.0},
                      Point3{.x = 2.0, .y = 0.0, .z = 0.0}};
    flat.triangles = {{0, 1, 2}};
    refused(flat);
}

TEST(MeshImport, AStopRequestedBeforeTheCallCancelsIt) {
    std::stop_source source;
    source.request_stop();
    const Interrupt interrupt{source.get_token()};
    const auto read = shape_from_mesh(cube_at(Point3{.x = 0.0, .y = 0.0, .z = 0.0}),
                                      lilivy::core::Message::verbatim("test.stl"),
                                      MeshImportOptions{}, interrupt);
    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().kind, GeometryErrorKind::Cancelled);
}

}  // namespace
}  // namespace lilivy::geometry
