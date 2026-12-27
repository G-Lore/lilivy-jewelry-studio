// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/interrupt.hpp"

#include <BOPAlgo_Alerts.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <NCollection_List.hxx>
#include <Standard_Type.hxx>
#include <TopoDS_Shape.hxx>

#include <gtest/gtest.h>

#include <array>
#include <expected>
#include <numbers>
#include <stop_token>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "progress.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;

constexpr double kPi = std::numbers::pi;
constexpr double kSide = 10.0;
constexpr double kToolRadius = 2.0;
// The cube less the cylinder through it, top to bottom.
constexpr double kCutVolume = (kSide * kSide * kSide) - (kPi * kToolRadius * kToolRadius * kSide);
// Volumes agree with their formulas to this, relative to the volume.
constexpr double kRelative = 1e-6;

/// `shape`, which the test expects to have been made.
Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.value_or(make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0}).value());
}

Shape cube() { return made(make_box(Millimetres{kSide}, Millimetres{kSide}, Millimetres{kSide})); }

/// A cylinder down through the middle of `cube()`, longer than it.
Shape through_tool() {
    return made(make_cylinder({.x = kSide / 2.0, .y = kSide / 2.0, .z = -1.0},
                              {.x = 0.0, .y = 0.0, .z = 1.0}, Millimetres{kToolRadius},
                              Millimetres{kSide + 2.0}));
}

void expect_volume(const Shape& shape, double expected) {
    const auto enclosed = volume(shape);
    ASSERT_TRUE(enclosed.has_value()) << enclosed.error().message.text();
    EXPECT_NEAR(*enclosed, expected, expected * kRelative);
}

// The interrupt alone: a stage maps the reports into its share of the
// whole, and the inert interrupt records nothing.
TEST(Interrupt, StageMapsReportsIntoItsShare) {
    const std::stop_source source;
    const Interrupt interrupt{source.get_token()};
    EXPECT_FALSE(interrupt.stopped());
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 0.0);
    interrupt.report(0.5);
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 0.5);
    interrupt.stage(1, 2);
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 0.5);
    interrupt.report(0.5);
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 0.75);
    interrupt.report(2.0);
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 1.0);
    interrupt.stage(5, 4);  // Past the last: the last.
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 0.75);
    interrupt.stage(0, 0);  // No stages: ignored.
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 0.75);
}

TEST(Interrupt, StopIsSeen) {
    std::stop_source source;
    const Interrupt interrupt{source.get_token()};
    EXPECT_FALSE(interrupt.stopped());
    source.request_stop();
    EXPECT_TRUE(interrupt.stopped());
}

TEST(Interrupt, NeverStopsAndRecordsNothing) {
    const Interrupt& never = Interrupt::never();
    EXPECT_FALSE(never.stopped());
    never.stage(1, 2);
    never.report(1.0);
    EXPECT_DOUBLE_EQ(never.fraction(), 0.0);
}

// The kernel's own run honours the break: a boolean built with the
// progress of a stopped interrupt ends with the kernel's user-break alert,
// which is what makes a long `Build` stop when asked, not only after it.
TEST(Progress, KernelSeesTheBreak) {
    std::stop_source source;
    source.request_stop();
    const Interrupt interrupt{source.get_token()};
    NCollection_List<TopoDS_Shape> arguments;
    arguments.Append(detail::ShapeAccess::occt(cube()));
    NCollection_List<TopoDS_Shape> tools;
    tools.Append(detail::ShapeAccess::occt(through_tool()));
    BRepAlgoAPI_Cut maker;
    maker.SetArguments(arguments);
    maker.SetTools(tools);
    maker.SetRunParallel(false);
    detail::Progress progress{interrupt};
    maker.Build(progress.start());
    EXPECT_TRUE(maker.HasError(STANDARD_TYPE(BOPAlgo_AlertUserBreak)));
}

// A boolean stopped before it starts is cancelled, and its inputs are as
// they were: the same call, never stopped, cuts them as it would have.
TEST(Cancel, StoppedDifferenceLeavesInputs) {
    std::stop_source source;
    source.request_stop();
    const Interrupt interrupt{source.get_token()};
    const Shape target = cube();
    const std::array tools{through_tool()};
    const auto cut = boolean_difference(target, tools, interrupt);
    ASSERT_FALSE(cut.has_value());
    EXPECT_EQ(cut.error().kind, GeometryErrorKind::Cancelled) << cut.error().message.text();
    EXPECT_TRUE(is_solids(target));
    expect_volume(target, kSide * kSide * kSide);
    expect_volume(made(boolean_difference(target, tools, Interrupt::never())), kCutVolume);
}

TEST(Cancel, StoppedUnionAndIntersection) {
    std::stop_source source;
    source.request_stop();
    const Interrupt interrupt{source.get_token()};
    const std::array solids{cube(), through_tool()};
    const auto united = boolean_union(solids, interrupt);
    ASSERT_FALSE(united.has_value());
    EXPECT_EQ(united.error().kind, GeometryErrorKind::Cancelled) << united.error().message.text();
    const auto common = boolean_intersection(solids[0], solids[1], interrupt);
    ASSERT_FALSE(common.has_value());
    EXPECT_EQ(common.error().kind, GeometryErrorKind::Cancelled) << common.error().message.text();
}

// A completed boolean has reported its progress through to the whole.
TEST(Cancel, CompletedDifferenceReachesTheWhole) {
    const std::stop_source source;
    const Interrupt interrupt{source.get_token()};
    const std::array tools{through_tool()};
    expect_volume(made(boolean_difference(cube(), tools, interrupt)), kCutVolume);
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 1.0);
}

}  // namespace
}  // namespace lilivy::geometry
