// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/boolean.hpp"

#include <BOPAlgo_Alerts.hxx>
#include <BRepAlgoAPI_BooleanOperation.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <NCollection_List.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <Standard_Type.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Shape.hxx>

#include <cmath>
#include <cstddef>
#include <expected>
#include <span>
#include <sstream>
#include <string>
#include <utility>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "progress.hpp"
#include "shape_access.hpp"
#include "topology.hpp"
#include "valid.hpp"

namespace lilivy::geometry {

namespace {

using ShapeList = NCollection_List<TopoDS_Shape>;

/// Appends each of `shapes` to `list`, or refuses the first that is not
/// solids only, naming it by its place among all the inputs of the
/// operation, counted from 1: `first` is the place of `shapes[0]`.
std::expected<void, GeometryError> add_solids(std::span<const Shape> shapes, std::size_t first,
                                              ShapeList& list) {
    for (std::size_t index = 0; index < shapes.size(); ++index) {
        const TopoDS_Shape& occt = detail::ShapeAccess::occt(shapes[index]);
        if (!detail::is_solids(occt)) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "input %1 must be a solid"), first + index);
        }
        list.Append(occt);
    }
    return {};
}

/// How many solids `shape` holds.
int solids_in(const TopoDS_Shape& shape) {
    int count = 0;
    for (TopExp_Explorer solid{shape, TopAbs_SOLID}; solid.More(); solid.Next()) {
        ++count;
    }
    return count;
}

/// The volume `shape` encloses, signed as the kernel computes it.
double enclosed(const TopoDS_Shape& shape) {
    GProp_GProps properties;
    BRepGProp::VolumeProperties(shape, properties);
    return properties.Mass();
}

/// The area of `shape`'s faces.
double area(const TopoDS_Shape& shape) {
    GProp_GProps properties;
    BRepGProp::SurfaceProperties(shape, properties);
    return properties.Mass();
}

/// Whether `merged`, the result of joining the faces of `result`, is the
/// same solids: as many, valid, and enclosing the same volume, give or take
/// each face moving by the modeling tolerance, which joining faces the
/// fuzzy value let touch can do. Joining is not always sound: in OCCT 8.0.1
/// it takes the two spherical faces of the lens that two equal spheres
/// share for one surface, and closes them into a whole sphere.
bool same_solid(const TopoDS_Shape& merged, const TopoDS_Shape& result) {
    if (merged.IsNull() || solids_in(merged) != solids_in(result) ||
        !BRepCheck_Analyzer{merged}.IsValid()) {
        return false;
    }
    const double slack = kModelingTolerance.value() * area(result);
    return std::abs(enclosed(merged) - enclosed(result)) <= slack;
}

/// The error of the operation `what`, stopped through its `Interrupt`.
std::unexpected<GeometryError> cancelled(const core::Message& what) {
    return detail::fail(GeometryErrorKind::Cancelled, core::marked("Message", "%1 was cancelled"),
                        what);
}

/// Runs `maker` on `arguments` and `tools`, solids only, numbered in that
/// order, and gives its result, merged and checked, named `what` ("the
/// union"); a result with no solid is refused with `empty`. The kernel polls
/// `interrupt` for a stop and reports its progress to it.
std::expected<Shape, GeometryError> run(BRepAlgoAPI_BooleanOperation& maker,
                                        std::span<const Shape> arguments,
                                        std::span<const Shape> tools, const core::Message& what,
                                        const core::Message& empty, const Interrupt& interrupt) {
    ShapeList argument_list;
    ShapeList tool_list;
    if (auto added = add_solids(arguments, 1, argument_list); !added) {
        return std::unexpected{std::move(added).error()};
    }
    if (auto added = add_solids(tools, arguments.size() + 1, tool_list); !added) {
        return std::unexpected{std::move(added).error()};
    }
    maker.SetArguments(argument_list);
    maker.SetTools(tool_list);
    // The kernel's own threads would share the inputs' faces among them;
    // long work runs on one thread of ours instead (ADR024).
    maker.SetRunParallel(false);
    // Left to itself, the kernel raises the tolerances of the inputs' own
    // vertices and edges where they meet, in the shapes the document and
    // its undo history still hold.
    maker.SetNonDestructive(true);
    maker.SetFuzzyValue(kModelingTolerance.value());
    detail::Progress progress{interrupt};
    maker.Build(progress.start());
    // A stop seen by the kernel leaves its alert; one requested after the
    // kernel last looked still means the result is not wanted.
    if (maker.HasError(STANDARD_TYPE(BOPAlgo_AlertUserBreak)) || interrupt.stopped()) {
        return cancelled(what);
    }
    if (maker.HasErrors()) {
        std::ostringstream alerts;
        maker.DumpErrors(alerts);
        std::string reported = std::move(alerts).str();
        while (!reported.empty() && (reported.back() == '\n' || reported.back() == ' ')) {
            reported.pop_back();
        }
        return detail::fail(GeometryErrorKind::KernelFailure,
                            core::marked("Message", "%1 failed: %2"), what, reported);
    }
    const TopoDS_Shape& result = maker.Shape();
    if (!TopExp_Explorer{result, TopAbs_SOLID}.More()) {
        return detail::fail(GeometryErrorKind::InvalidArgument, empty);
    }
    // The kernel splits faces where the inputs met; faces on one surface
    // are joined back, so the result has the faces a person would draw.
    ShapeUpgrade_UnifySameDomain unify{result, true, true, false};
    unify.Build();
    std::expected<Shape, GeometryError> finished = same_solid(unify.Shape(), result)
                                                       ? detail::ShapeAccess::wrap(unify.Shape())
                                                       : detail::valid(result, what);
    // Joining the faces and checking the result take time the kernel does
    // not report: a stop requested meanwhile still means it is not wanted.
    if (interrupt.stopped()) {
        return cancelled(what);
    }
    return finished;
}

}  // namespace

std::expected<Shape, GeometryError> boolean_union(std::span<const Shape> solids) noexcept {
    return boolean_union(solids, Interrupt::never());
}

std::expected<Shape, GeometryError> boolean_union(std::span<const Shape> solids,
                                                  const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        constexpr std::size_t kLeast = 2;
        if (solids.size() < kLeast) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "a union needs two solids or more, not %1"),
                                solids.size());
        }
        BRepAlgoAPI_Fuse maker;
        return run(maker, solids.first(1), solids.subspan(1), core::phrase("Message", "the union"),
                   core::phrase("Message", "the union is empty"), interrupt);
    });
}

std::expected<Shape, GeometryError> boolean_difference(const Shape& target,
                                                       std::span<const Shape> tools) noexcept {
    return boolean_difference(target, tools, Interrupt::never());
}

std::expected<Shape, GeometryError> boolean_difference(const Shape& target,
                                                       std::span<const Shape> tools,
                                                       const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (tools.empty()) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "a difference needs one tool or more"));
        }
        BRepAlgoAPI_Cut maker;
        return run(maker, std::span{&target, 1}, tools, core::phrase("Message", "the difference"),
                   core::phrase("Message", "the tools take all of the target: nothing is left"),
                   interrupt);
    });
}

std::expected<Shape, GeometryError> boolean_intersection(const Shape& first,
                                                         const Shape& second) noexcept {
    return boolean_intersection(first, second, Interrupt::never());
}

std::expected<Shape, GeometryError> boolean_intersection(const Shape& first, const Shape& second,
                                                         const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        BRepAlgoAPI_Common maker;
        return run(maker, std::span{&first, 1}, std::span{&second, 1},
                   core::phrase("Message", "the intersection"),
                   core::phrase("Message", "the solids do not overlap"), interrupt);
    });
}

}  // namespace lilivy::geometry
