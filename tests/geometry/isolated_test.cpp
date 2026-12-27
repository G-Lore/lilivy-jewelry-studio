// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/shape.hpp"

#include <BRep_Tool.hxx>
#include <Geom2d_Curve.hxx>
#include <Geom_Curve.hxx>
#include <Geom_Surface.hxx>
#include <Standard_Transient.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <expected>
#include <numbers>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <thread>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/fillet.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/surface.hpp"
#include "lilivy/geometry/tessellate.hpp"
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

/// What `shape` is made of in the kernel, each part by its address: the
/// faces, edges and vertices (their `TShape`s), and the surfaces, curves
/// and curves on surfaces under them.
struct Parts {
    std::set<const Standard_Transient*> topology;
    std::set<const Standard_Transient*> geometry;
};

Parts parts_of(const Shape& shape) {
    const TopoDS_Shape& occt = detail::ShapeAccess::occt(shape);
    Parts parts;
    for (const TopAbs_ShapeEnum kind : {TopAbs_FACE, TopAbs_EDGE, TopAbs_VERTEX}) {
        for (TopExp_Explorer found{occt, kind}; found.More(); found.Next()) {
            parts.topology.insert(found.Current().TShape().get());
        }
    }
    for (TopExp_Explorer found{occt, TopAbs_FACE}; found.More(); found.Next()) {
        const TopoDS_Face& face = TopoDS::Face(found.Current());
        parts.geometry.insert(BRep_Tool::Surface(face).get());
        for (TopExp_Explorer edges{face, TopAbs_EDGE}; edges.More(); edges.Next()) {
            const TopoDS_Edge& edge = TopoDS::Edge(edges.Current());
            double first = 0.0;
            double last = 0.0;
            if (const auto curve = BRep_Tool::Curve(edge, first, last); !curve.IsNull()) {
                parts.geometry.insert(curve.get());
            }
            if (const auto on_face = BRep_Tool::CurveOnSurface(edge, face, first, last);
                !on_face.IsNull()) {
                parts.geometry.insert(on_face.get());
            }
        }
    }
    return parts;
}

/// How many of `copy`'s parts are also `source`'s.
std::size_t shared(const std::set<const Standard_Transient*>& source,
                   const std::set<const Standard_Transient*>& copy) {
    std::size_t count = 0;
    for (const Standard_Transient* part : copy) {
        count += source.contains(part) ? 1U : 0U;
    }
    return count;
}

void expect_isolated(const Shape& source) {
    const Shape copy = made(isolated(source));
    const Parts from = parts_of(source);
    const Parts to = parts_of(copy);
    ASSERT_FALSE(to.topology.empty());
    ASSERT_FALSE(to.geometry.empty());
    EXPECT_EQ(shared(from.topology, to.topology), 0U) << "a face, edge or vertex is shared";
    EXPECT_EQ(shared(from.geometry, to.geometry), 0U) << "a surface or curve is shared";
    const auto source_volume = volume(source);
    ASSERT_TRUE(source_volume.has_value());
    expect_volume(copy, *source_volume);
}

// An isolated copy shares no part with its source, down to the surfaces
// and curves: a copy of the faces and edges alone (`copyGeom` false)
// would still share them.
TEST(Isolated, FilletedBoxSharesNothing) {
    const std::array edge{EdgeId{0}};
    expect_isolated(made(fillet(cube(), edge, Millimetres{1.0})));
}

TEST(Isolated, TorusSharesNothing) {
    expect_isolated(made(make_torus({.x = 0.0, .y = 0.0, .z = 0.0}, {.x = 0.0, .y = 0.0, .z = 1.0},
                                    Millimetres{5.0}, Millimetres{1.5})));
}

// The isolation rule (ADR024): a difference of isolated copies on a thread
// of its own while this thread meshes, fillets and finds surface points on
// their sources, the shapes a document would still hold. Both sides come
// out whole. A race here would show under ASan or Valgrind as a crash or an
// invalid read, not as a wrong value; the test bounds how long this thread
// works, not how long the other takes.
TEST(Isolation, DifferenceOnAThreadBesideMeshing) {
    const Shape target = cube();
    const Shape tool = through_tool();
    const Shape target_copy = made(isolated(target));
    const Shape tool_copy = made(isolated(tool));
    std::optional<std::expected<Shape, GeometryError>> cut;
    std::atomic<bool> done{false};
    std::jthread worker{[&](const std::stop_token& token) {
        const Interrupt interrupt{token};
        cut = boolean_difference(target_copy, std::span{&tool_copy, 1}, interrupt);
        done.store(true, std::memory_order_release);
    }};
    constexpr int kMostRounds = 20;
    const std::array edge{EdgeId{0}};
    constexpr double kCoarsest = 0.2;
    int round = 0;
    do {
        // A finer deflection each round, so the faces are meshed again: the
        // kernel keeps a triangulation as fine as the one asked for.
        const Millimetres deflection{kCoarsest / static_cast<double>(round + 1)};
        const auto target_mesh = tessellate(target, deflection);
        ASSERT_TRUE(target_mesh.has_value()) << target_mesh.error().message.text();
        const auto tool_mesh = tessellate(tool, deflection);
        ASSERT_TRUE(tool_mesh.has_value()) << tool_mesh.error().message.text();
        expect_volume(made(fillet(target, edge, Millimetres{1.0})),
                      (kSide * kSide * kSide) - ((1.0 - (kPi / 4.0)) * kSide));
        const auto frame =
            surface_frame(tool, {.x = 8.0, .y = 5.0, .z = 5.0}, {.x = 1.0, .y = 0.0, .z = 0.0});
        ASSERT_TRUE(frame.has_value()) << frame.error().message.text();
        EXPECT_NEAR(frame->normal.x, 1.0, kRelative);
        ++round;
    } while (!done.load(std::memory_order_acquire) && round < kMostRounds);
    worker.join();
    ASSERT_TRUE(cut.has_value());
    ASSERT_TRUE(cut->has_value()) << cut->error().message.text();
    expect_volume(**cut, kCutVolume);
}

}  // namespace
}  // namespace lilivy::geometry
