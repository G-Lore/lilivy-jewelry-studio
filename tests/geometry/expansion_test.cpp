// SPDX-License-Identifier: GPL-3.0-or-later
#include "expansion.hpp"

#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>

#include "import_check.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "shape_access.hpp"
#include "triangulate.hpp"

namespace lilivy::geometry::detail {
namespace {

constexpr std::uintmax_t kNoCap = std::numeric_limits<std::uintmax_t>::max() / 4;

/// A part that names the next twice, `levels` times, the last naming none.
Parts doubling(std::size_t levels) {
    Parts parts(levels + 1);
    for (std::size_t level = 0; level < levels; ++level) {
        parts[level] = {level + 1, level + 1};
    }
    return parts;
}

/// The same of compounds, each naming the next `copies` times and the last
/// `below`, a vertex.
TopoDS_Shape nested(
    int levels, int copies,
    TopoDS_Shape below = BRepBuilderAPI_MakeVertex{gp_Pnt{1.0, 2.0, 3.0}}.Vertex()) {
    const BRep_Builder builder;
    for (int level = 0; level < levels; ++level) {
        TopoDS_Compound above;
        builder.MakeCompound(above);
        for (int copy = 0; copy < copies; ++copy) {
            builder.Add(above, below);
        }
        below = above;
    }
    return below;
}

TEST(Expansion, CountsEveryWayDown) {
    const auto none = expansion_of({}, kNoCap);
    ASSERT_TRUE(none.has_value());
    EXPECT_EQ(none->leaves, 0U);
    // Two tops, one of them a part of its own; 0 names 1 twice and 2 once,
    // and 1 names 2.
    const auto some = expansion_of({{1, 1, 2}, {2}, {}, {}}, kNoCap);
    ASSERT_TRUE(some.has_value());
    EXPECT_EQ(some->leaves, 4U);
    EXPECT_EQ(some->depth, 3U);
}

TEST(Expansion, CountsWhatDoublesWithoutWalkingIt) {
    const auto billion = expansion_of(doubling(30), kNoCap);
    ASSERT_TRUE(billion.has_value());
    EXPECT_EQ(billion->leaves, std::uintmax_t{1} << 30U);
    EXPECT_EQ(billion->depth, 31U);
    // Past what the number holds: it stops at the cap.
    constexpr std::uintmax_t kCap = 1'000;
    const auto more = expansion_of(doubling(1'000), kCap);
    ASSERT_TRUE(more.has_value());
    EXPECT_EQ(more->leaves, kCap);
}

TEST(Expansion, FindsAPartThatHoldsItself) {
    EXPECT_FALSE(expansion_of({{0}}, kNoCap).has_value());
    EXPECT_FALSE(expansion_of({{1}, {2}, {1}}, kNoCap).has_value());
}

// Forty levels of two come to a million million: refused at once, where the
// kernel's own check would not end.
TEST(ImportRefusal, RefusesAShapeThatDoublesAtEveryLevel) {
    const auto refused = import_refusal(nested(40, 2));
    ASSERT_TRUE(refused.has_value());
    EXPECT_EQ(refused->text(), "is made of too many parts within parts");
    EXPECT_FALSE(import_refusal(nested(10, 2)).has_value());
}

// What one shape takes, the next that shares the budget has not.
TEST(ExpansionBudget, IsSharedByTheShapesThatTakeFromIt) {
    const TopoDS_Shape sixteen_million = nested(24, 2);
    ExpansionBudget small{1'000};  // A small file has the floor.
    EXPECT_TRUE(small.take(sixteen_million));
    EXPECT_FALSE(small.take(sixteen_million));
    EXPECT_TRUE(small.take(nested(20, 2)));
    EXPECT_FALSE(small.take(nested(64, 1)));  // Too deep, however few.
    ExpansionBudget large{50'000'000};
    EXPECT_TRUE(large.take(sixteen_million));
    EXPECT_TRUE(large.take(sixteen_million));
    EXPECT_FALSE(large.take(nested(25, 2)));
}

TEST(ImportRefusal, RefusesAShapeNestedTooDeep) {
    EXPECT_FALSE(import_refusal(nested(63, 1)).has_value());
    const auto refused = import_refusal(nested(64, 1));
    ASSERT_TRUE(refused.has_value());
    EXPECT_EQ(refused->text(), "is made of too many parts within parts");
}

// A ball meshed once and named sixteen thousand times: its corners are few, and
// its triangles would fill the memory.
TEST(Triangulate, RefusesMoreTrianglesThanTheCap) {
    const auto ball = make_sphere({.x = 0.0, .y = 0.0, .z = 0.0}, core::Millimetres{5.0});
    ASSERT_TRUE(ball.has_value());
    constexpr core::Millimetres kFine{0.002};
    const auto one = triangulate(ShapeAccess::occt(*ball), kFine);
    ASSERT_TRUE(one.has_value()) << one.error().message.text();
    ASSERT_GT(one->triangles.size() << 14U, kTriangleCap);
    const auto many = triangulate(nested(14, 2, ShapeAccess::occt(*ball)), kFine);
    ASSERT_FALSE(many.has_value());
    EXPECT_EQ(many.error().kind, GeometryErrorKind::InvalidArgument);
    EXPECT_EQ(many.error().message.text(), "the mesh would have more than 20000000 triangles");
}

TEST(ImportRefusal, TakesASolid) {
    const auto ball = make_sphere({.x = 0.0, .y = 0.0, .z = 0.0}, core::Millimetres{5.0});
    ASSERT_TRUE(ball.has_value());
    EXPECT_FALSE(import_refusal(ShapeAccess::occt(*ball)).has_value());
}

}  // namespace
}  // namespace lilivy::geometry::detail
