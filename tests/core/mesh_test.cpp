// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/mesh.hpp"

#include <gtest/gtest.h>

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

}  // namespace
}  // namespace lilivy::core
