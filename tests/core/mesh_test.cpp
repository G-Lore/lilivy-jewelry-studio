// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/mesh.hpp"

#include <gtest/gtest.h>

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

}  // namespace
}  // namespace lilivy::core
