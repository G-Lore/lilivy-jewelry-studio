// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/mesh.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace lilivy::core {
namespace {

TEST(MeshBounds, EmptyMeshHasNoBounds) { EXPECT_FALSE(bounds(Mesh{}).has_value()); }

TEST(MeshBounds, SingleTriangleSpansItsCorners) {
    // Each corner holds the minimum on one axis and the maximum on another,
    // so a bound that reads only the first or the last point fails.
    Mesh mesh;
    mesh.positions = {{1.0, -2.0, 3.0}, {4.0, 5.0, -6.0}, {-7.0, 8.0, 9.0}};
    mesh.triangles = {{0, 1, 2}};
    const auto box = bounds(mesh);
    ASSERT_TRUE(box.has_value());
    EXPECT_DOUBLE_EQ(box->min.x, -7.0);
    EXPECT_DOUBLE_EQ(box->min.y, -2.0);
    EXPECT_DOUBLE_EQ(box->min.z, -6.0);
    EXPECT_DOUBLE_EQ(box->max.x, 4.0);
    EXPECT_DOUBLE_EQ(box->max.y, 8.0);
    EXPECT_DOUBLE_EQ(box->max.z, 9.0);
}

TEST(MeshBoundaryEdges, EmptyMeshHasNone) { EXPECT_TRUE(boundary_edges(Mesh{}).empty()); }

TEST(MeshBoundaryEdges, LoneTriangleIsAllBoundary) {
    Mesh mesh;
    mesh.positions = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
    mesh.triangles = {{2, 0, 1}};
    EXPECT_EQ(boundary_edges(mesh), (std::vector<MeshEdge>{{0, 1}, {0, 2}, {1, 2}}));
}

// A quad split along 0-2: the diagonal is shared, whichever way each
// triangle walks it, and is not a boundary.
TEST(MeshBoundaryEdges, SharedDiagonalIsLeftOut) {
    Mesh mesh;
    mesh.positions = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0}};
    mesh.triangles = {{0, 1, 2}, {0, 2, 3}};
    EXPECT_EQ(boundary_edges(mesh), (std::vector<MeshEdge>{{0, 1}, {0, 3}, {1, 2}, {2, 3}}));
}

// A triangle that repeats an index has no area and no edges: it neither adds
// an edge from a position to itself nor hides a real border it lies along.
TEST(MeshBoundaryEdges, DegenerateTriangleIsIgnored) {
    Mesh mesh;
    mesh.positions = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}};
    mesh.triangles = {{0, 1, 2}, {0, 0, 1}};
    EXPECT_EQ(boundary_edges(mesh), (std::vector<MeshEdge>{{0, 1}, {0, 2}, {1, 2}}));
}

// A closed tetrahedron sharing its positions: every edge has two triangles,
// so none is drawn. Faces that share positions read as one smooth surface.
TEST(MeshBoundaryEdges, ClosedSurfaceSharingPositionsHasNone) {
    Mesh mesh;
    mesh.positions = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}};
    mesh.triangles = {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {0, 3, 2}};
    EXPECT_TRUE(boundary_edges(mesh).empty());
}

// A cube of `side` from the origin as tessellation gives it: each face with
// four positions of its own, two triangles wound outward.
Mesh unwelded_cube(double side) {
    // Each face's corners, counter-clockwise seen from outside.
    const std::array<std::array<Point3, 4>, 6> faces{{
        {{{0, 0, 0}, {0, 1, 0}, {1, 1, 0}, {1, 0, 0}}},  // z = 0
        {{{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}}},  // z = 1
        {{{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}},  // y = 0
        {{{0, 1, 0}, {0, 1, 1}, {1, 1, 1}, {1, 1, 0}}},  // y = 1
        {{{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}}},  // x = 0
        {{{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}}},  // x = 1
    }};
    Mesh mesh;
    for (const auto& face : faces) {
        const auto base = static_cast<std::uint32_t>(mesh.positions.size());
        for (const Point3& corner : face) {
            mesh.positions.push_back({corner.x * side, corner.y * side, corner.z * side});
        }
        mesh.triangles.push_back({base, base + 1, base + 2});
        mesh.triangles.push_back({base, base + 2, base + 3});
    }
    return mesh;
}

// Unwelded, every face of the cube is an open patch with four borders;
// welded, its eight corners are shared and the cube is closed, with the
// volume of the cube.
TEST(MeshWeld, WeldedCubeIsClosed) {
    const Mesh cube = unwelded_cube(2.0);
    const MeshClosure open = mesh_closure(cube);
    EXPECT_EQ(open.boundary_edges, 24U);
    EXPECT_EQ(open.non_manifold_edges, 0U);

    const Mesh welded = weld(cube, 1e-6);
    EXPECT_EQ(welded.positions.size(), 8U);
    EXPECT_EQ(welded.triangles.size(), 12U);
    EXPECT_TRUE(welded.normals.empty());
    const MeshClosure closed = mesh_closure(welded);
    EXPECT_EQ(closed.boundary_edges, 0U);
    EXPECT_EQ(closed.non_manifold_edges, 0U);
    EXPECT_NEAR(volume(welded), 8.0, 1e-12);
}

// Without its top, the cube has a square hole: four boundary edges.
TEST(MeshWeld, CubeWithAFaceRemovedHasFourBoundaryEdges) {
    Mesh cube = unwelded_cube(1.0);
    cube.triangles.erase(cube.triangles.begin() + 2, cube.triangles.begin() + 4);  // z = 1
    const MeshClosure closure = mesh_closure(weld(cube, 1e-6));
    EXPECT_EQ(closure.boundary_edges, 4U);
    EXPECT_EQ(closure.non_manifold_edges, 0U);
}

// A fin on a closed cube: a triangle with corners of its own, two of them
// where an edge of the cube is. Only welding by position makes them the
// cube's, and then that edge has three triangles: not manifold, and the
// fin's two other edges are open.
TEST(MeshWeld, FinEdgeIsNonManifold) {
    Mesh mesh = unwelded_cube(1.0);
    const auto base = static_cast<std::uint32_t>(mesh.positions.size());
    mesh.positions.push_back({0.0, 0.0, 1.0});
    mesh.positions.push_back({1.0, 0.0, 1.0});
    mesh.positions.push_back({0.5, -1.0, 2.0});
    mesh.triangles.push_back({base, base + 1, base + 2});
    const MeshClosure closure = mesh_closure(weld(mesh, 1e-6));
    EXPECT_EQ(closure.non_manifold_edges, 1U);
    EXPECT_EQ(closure.boundary_edges, 2U);
}

// Positions join by distance, not by a grid: two on either side of a cell
// border join, two a little more than the tolerance apart do not, and each
// joins the first position kept.
TEST(MeshWeld, JoinsWithinTheToleranceAcrossCellBorders) {
    constexpr double kTolerance = 1e-3;
    Mesh mesh;
    mesh.positions = {{0.999e-3, 0.0, 0.0},  // Cell 0 on x.
                      {1.001e-3, 0.0, 0.0},  // Cell 1, 2 µm away: joins 0.
                      {2.2e-3, 0.0, 0.0},    // 1.2 tolerances from 0: kept.
                      {0.0, 0.0, 5.0},       // Far: kept.
                      {0.0, 0.0, 5.0005}};   // Joins 3.
    mesh.triangles = {{0, 2, 3}, {1, 2, 4}};
    const Mesh welded = weld(mesh, kTolerance);
    ASSERT_EQ(welded.positions.size(), 3U);
    EXPECT_DOUBLE_EQ(welded.positions[0].x, 0.999e-3);
    EXPECT_DOUBLE_EQ(welded.positions[1].x, 2.2e-3);
    EXPECT_DOUBLE_EQ(welded.positions[2].z, 5.0);
    EXPECT_EQ(welded.triangles, (std::vector<std::array<std::uint32_t, 3>>{{0, 1, 2}, {0, 1, 2}}));
}

// A position within the tolerance of two kept ones joins the one kept
// first, even when the later one lies in a cell searched after it.
TEST(MeshWeld, JoinsTheFirstKeptOfTwoWithinReach) {
    Mesh mesh;
    mesh.positions = {{0.2e-3, 0.0, 0.0},  // Cell 0: kept first.
                      {1.5e-3, 0.0, 0.0},  // Cell 1, 1.3 tolerances away: kept.
                      {0.9e-3, 0.0, 0.0},  // Within reach of both.
                      {0.0, 0.0, 5.0}};
    mesh.triangles = {{2, 1, 3}};
    const Mesh welded = weld(mesh, 1e-3);
    ASSERT_EQ(welded.positions.size(), 3U);
    // Joined to the second, the triangle would have collapsed.
    EXPECT_EQ(welded.triangles, (std::vector<std::array<std::uint32_t, 3>>{{0, 1, 2}}));
}

// A triangle whose corners weld together has no area and is left out; one
// naming a position the mesh does not have is left out too.
TEST(MeshWeld, DropsTrianglesThatCollapse) {
    Mesh mesh;
    mesh.positions = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {1e-7, 0.0, 0.0}};
    mesh.normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
    mesh.triangles = {{0, 1, 2}, {3, 1, 0}, {0, 1, 9}};
    const Mesh welded = weld(mesh, 1e-6);
    EXPECT_EQ(welded.positions.size(), 3U);
    EXPECT_EQ(welded.triangles, (std::vector<std::array<std::uint32_t, 3>>{{0, 1, 2}}));
    EXPECT_TRUE(welded.normals.empty());
}

// A tolerance that is not positive and finite joins only equal positions
// (-0 and +0 among them); a position that is not finite joins none.
TEST(MeshWeld, WithoutToleranceJoinsOnlyEqualPositions) {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    Mesh mesh;
    mesh.positions = {
        {0.0, 1.0, 2.0}, {-0.0, 1.0, 2.0}, {1e-12, 1.0, 2.0}, {nan, 0.0, 0.0}, {nan, 0.0, 0.0}};
    for (const double tolerance : {0.0, -1.0, nan, std::numeric_limits<double>::infinity()}) {
        EXPECT_EQ(weld(mesh, tolerance).positions.size(), 4U) << tolerance;
    }
    EXPECT_EQ(weld(mesh, 1e-6).positions.size(), 3U);
}

// A mesh wound inward encloses a negative volume; one with an index past
// its positions has none.
TEST(MeshVolume, SignFollowsTheWinding) {
    Mesh cube = weld(unwelded_cube(3.0), 1e-6);
    EXPECT_NEAR(volume(cube), 27.0, 1e-12);
    for (auto& [a, b, c] : cube.triangles) {
        std::swap(b, c);
    }
    EXPECT_NEAR(volume(cube), -27.0, 1e-12);
    cube.triangles.push_back({0, 1, 99});
    EXPECT_TRUE(std::isnan(volume(cube)));
    EXPECT_EQ(volume(Mesh{}), 0.0);
}

}  // namespace
}  // namespace lilivy::core
