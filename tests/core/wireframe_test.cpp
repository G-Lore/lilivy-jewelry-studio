// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/wireframe.hpp"

#include <gtest/gtest.h>

namespace lilivy::core {
namespace {

TEST(WireframeBounds, EmptyWireframeHasNoBounds) {
    EXPECT_FALSE(bounds(Wireframe{}).has_value());
    // Edges with nothing to draw (seams) add no extent either.
    EXPECT_FALSE(bounds(Wireframe{.edges = {Polyline{}, Polyline{}}}).has_value());
}

TEST(WireframeBounds, SpansEveryPointOfEveryEdge) {
    // The extremes are spread over two edges, behind an empty one, and over
    // the first, middle and last points: a bound that reads one edge, or
    // only its ends, fails.
    const Wireframe wireframe{
        .edges = {
            Polyline{},
            Polyline{.points = {{1.0, -2.0, 3.0}, {4.0, 5.0, -6.0}}},
            Polyline{.points = {{0.0, 0.0, 0.0}, {-7.0, 8.0, 9.0}, {0.5, 0.5, 0.5}}},
        }};
    const auto box = bounds(wireframe);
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
