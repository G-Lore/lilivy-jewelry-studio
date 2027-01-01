// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/boolean.hpp"

#include <BOPAlgo_Alerts.hxx>
#include <BRepAlgoAPI_BooleanOperation.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <NCollection_List.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <Standard_Type.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <expected>
#include <iterator>
#include <limits>
#include <numeric>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "progress.hpp"
#include "shape_access.hpp"
#include "slices.hpp"
#include "topology.hpp"
#include "valid.hpp"

namespace lilivy::geometry {

namespace {

using ShapeList = NCollection_List<TopoDS_Shape>;

/// How many times wider than the smallest input a face turns to be cut into
/// the narrow slices: a ring beside a pavé's bead or a melee stone's seat.
constexpr double kMuchWider = 10.0;

/// How far, as a share of a solid's volume, the kernel's two measures of it
/// may differ once its faces are joined.
constexpr double kVolumeNoise = 2e-4;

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

/// The volume `shape` encloses, signed as the kernel computes it. To a precision
/// of its own: without one the kernel takes as many steps as it thinks a face
/// needs, too few for one with a hole near its edge, and a ring bored there
/// measured a five-hundredth less than it is (#223).
double enclosed(const TopoDS_Shape& shape) {
    constexpr double kPrecision = 1e-6;
    GProp_GProps properties;
    BRepGProp::VolumeProperties(shape, properties, kPrecision);
    return properties.Mass();
}

/// The area of `shape`'s faces.
double area(const TopoDS_Shape& shape) {
    GProp_GProps properties;
    BRepGProp::SurfaceProperties(shape, properties);
    return properties.Mass();
}

/// Whether `merged`, the result of joining the faces of `result`, is the
/// same solids: as many, nothing loose beside them, valid, and enclosing
/// the same volume, give or take each face moving by `moved`, which joining
/// faces the fuzzy value let touch can do. Joining is not always sound: in
/// OCCT 8.0.1 it takes the two spherical faces of the lens that two equal
/// spheres share for one surface, and closes them into a whole sphere.
bool same_solid(const TopoDS_Shape& merged, const TopoDS_Shape& result, double moved) {
    if (merged.IsNull() || solids_in(merged) != solids_in(result) || !detail::is_solids(merged) ||
        !BRepCheck_Analyzer{merged}.IsValid()) {
        return false;
    }
    const double held = enclosed(result);
    const double slack = (moved * area(result)) + (kVolumeNoise * std::abs(held));
    return std::abs(enclosed(merged) - held) <= slack;
}

/// The least side of the box round `shape`, in millimetres.
double least_side(const TopoDS_Shape& shape) {
    Bnd_Box box;
    BRepBndLib::Add(shape, box, false);
    if (box.IsVoid()) {
        return 0.0;
    }
    const gp_Pnt low = box.CornerMin();
    const gp_Pnt high = box.CornerMax();
    return std::min({high.X() - low.X(), high.Y() - low.Y(), high.Z() - low.Z()});
}

/// The least of the least sides of `shapes`.
double least_side(const ShapeList& shapes) {
    return std::accumulate(
        shapes.begin(), shapes.end(), std::numeric_limits<double>::infinity(),
        [](double least, const TopoDS_Shape& shape) { return std::min(least, least_side(shape)); });
}

/// `shapes`, inputs of one operation, with their round faces in slices,
/// which are added to `slices`; `least` is the smallest input's least side.
ShapeList sliced(const ShapeList& shapes, double least, std::vector<detail::Slice>& slices) {
    ShapeList cut;
    for (const TopoDS_Shape& shape : shapes) {
        detail::SlicedShape made = detail::sliced(shape, kMuchWider * least);
        cut.Append(made.shape);
        std::ranges::move(made.slices, std::back_inserter(slices));
    }
    return cut;
}

/// A copy of `shape` with faces and edges of its own, on the same surfaces
/// and curves: by its surface, a slice is known.
TopoDS_Shape own_copy(const TopoDS_Shape& shape) {
    BRepBuilderAPI_Copy copy{shape, false, false};
    return copy.Shape();
}

/// `result`, what the kernel made of inputs with faces in `slices`, with the
/// faces a person would draw: the slices joined back, and the faces the
/// kernel split where the inputs met joined where they lie on one surface.
/// Each joining that does not keep the same solids is left out. `moved` is how
/// far the operation let a face move.
///
/// Where a slice ended, the curve an input cut into the face stays in pieces:
/// the kernel can join them into one, but loses a bead that then meets it.
TopoDS_Shape with_whole_faces(const TopoDS_Shape& result, const std::vector<detail::Slice>& slices,
                              double moved) {
    TopoDS_Shape whole = result;
    if (!slices.empty()) {
        const TopoDS_Shape rejoined = detail::rejoined(own_copy(result), slices);
        if (same_solid(rejoined, result, moved)) {
            whole = rejoined;
        }
    }
    // Of a copy: it changes the edges of the shape it is given.
    ShapeUpgrade_UnifySameDomain unify{own_copy(whole), true, true, false};
    unify.Build();
    if (!unify.Shape().IsNull()) {
        detail::settle_holes(unify.Shape());
    }
    return same_solid(unify.Shape(), whole, moved) ? unify.Shape() : whole;
}

/// The error of the operation `what`, stopped through its `Interrupt`.
std::unexpected<GeometryError> cancelled(const core::Message& what) {
    return detail::fail(GeometryErrorKind::Cancelled, core::marked("Message", "%1 was cancelled"),
                        what);
}

/// Whether each of `shapes` is valid to the kernel.
bool all_valid(const ShapeList& shapes) {
    return std::ranges::all_of(
        shapes, [](const TopoDS_Shape& shape) { return BRepCheck_Analyzer{shape}.IsValid(); });
}

/// The solids one operation works on, with their faces in `slices`.
struct Inputs {
    ShapeList arguments;
    ShapeList tools;
    std::vector<detail::Slice> slices;
};

/// Runs `maker` on `inputs` and gives its result, merged and checked, named
/// `what` ("the union"); a result with no solid is refused with `empty`. The
/// inputs meet as `contact` says. The kernel polls `interrupt` for a stop and
/// reports its progress to it.
std::expected<Shape, GeometryError> made_of(BRepAlgoAPI_BooleanOperation& maker,
                                            const Inputs& inputs, const core::Message& what,
                                            const core::Message& empty, const Interrupt& interrupt,
                                            Contact contact) {
    maker.SetArguments(inputs.arguments);
    maker.SetTools(inputs.tools);
    // The kernel's own threads would share the inputs' faces among them;
    // long work runs on one thread of ours instead (ADR024).
    maker.SetRunParallel(false);
    // Left to itself, the kernel raises the tolerances of the inputs' own
    // vertices and edges where they meet, in the shapes the document and
    // its undo history still hold.
    maker.SetNonDestructive(true);
    const double fuzzy = contact == Contact::Touching ? kModelingTolerance.value() : 0.0;
    maker.SetFuzzyValue(fuzzy);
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
    // The shares its steps add up to may fall a hair short of the whole.
    interrupt.report(1.0);
    const TopoDS_Shape& result = maker.Shape();
    if (!TopExp_Explorer{result, TopAbs_SOLID}.More()) {
        return detail::fail(GeometryErrorKind::InvalidArgument, empty);
    }
    const TopoDS_Shape whole = with_whole_faces(result, inputs.slices, fuzzy);
    // The kernel may leave a face or an edge beside the solids, and call the
    // whole valid.
    std::expected<Shape, GeometryError> finished =
        detail::is_solids(whole)
            ? detail::valid(whole, what)
            : detail::fail(GeometryErrorKind::KernelFailure,
                           core::marked("Message", "%1 came out as an invalid shape"), what);
    // Joining the faces and checking the result take time the kernel does
    // not report: a stop requested meanwhile still means it is not wanted.
    if (interrupt.stopped()) {
        return cancelled(what);
    }
    return finished;
}

/// Runs `maker` on `arguments` and `tools`, solids only, numbered in that
/// order, as `made_of` does: on slices of their round faces, and on the solids
/// as they are if that fails and the slices were not sound themselves.
std::expected<Shape, GeometryError> run(BRepAlgoAPI_BooleanOperation& maker,
                                        std::span<const Shape> arguments,
                                        std::span<const Shape> tools, const core::Message& what,
                                        const core::Message& empty, const Interrupt& interrupt,
                                        Contact contact) {
    Inputs whole;
    if (auto added = add_solids(arguments, 1, whole.arguments); !added) {
        return std::unexpected{std::move(added).error()};
    }
    if (auto added = add_solids(tools, arguments.size() + 1, whole.tools); !added) {
        return std::unexpected{std::move(added).error()};
    }
    const double least = std::min(least_side(whole.arguments), least_side(whole.tools));
    Inputs cut;
    cut.arguments = sliced(whole.arguments, least, cut.slices);
    cut.tools = sliced(whole.tools, least, cut.slices);
    // Guarded, for joining the slices of a result may throw where they are
    // not sound.
    auto made =
        detail::guarded([&] { return made_of(maker, cut, what, empty, interrupt, contact); });
    if (made || made.error().kind != GeometryErrorKind::KernelFailure || cut.slices.empty() ||
        (all_valid(cut.arguments) && all_valid(cut.tools))) {
        return made;
    }
    return made_of(maker, whole, what, empty, interrupt, contact);
}

}  // namespace

std::expected<Shape, GeometryError> boolean_union(std::span<const Shape> solids) noexcept {
    return boolean_union(solids, Interrupt::never());
}

std::expected<Shape, GeometryError> boolean_union(std::span<const Shape> solids,
                                                  const Interrupt& interrupt,
                                                  Contact contact) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        constexpr std::size_t kLeast = 2;
        if (solids.size() < kLeast) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "a union needs two solids or more, not %1"),
                                solids.size());
        }
        BRepAlgoAPI_Fuse maker;
        return run(maker, solids.first(1), solids.subspan(1), core::phrase("Message", "the union"),
                   core::phrase("Message", "the union is empty"), interrupt, contact);
    });
}

std::expected<Shape, GeometryError> boolean_difference(const Shape& target,
                                                       std::span<const Shape> tools) noexcept {
    return boolean_difference(target, tools, Interrupt::never());
}

std::expected<Shape, GeometryError> boolean_difference(const Shape& target,
                                                       std::span<const Shape> tools,
                                                       const Interrupt& interrupt,
                                                       Contact contact) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (tools.empty()) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "a difference needs one tool or more"));
        }
        BRepAlgoAPI_Cut maker;
        return run(maker, std::span{&target, 1}, tools, core::phrase("Message", "the difference"),
                   core::phrase("Message", "the tools take all of the target: nothing is left"),
                   interrupt, contact);
    });
}

std::expected<Shape, GeometryError> boolean_intersection(const Shape& first,
                                                         const Shape& second) noexcept {
    return boolean_intersection(first, second, Interrupt::never());
}

std::expected<Shape, GeometryError> boolean_intersection(const Shape& first, const Shape& second,
                                                         const Interrupt& interrupt,
                                                         Contact contact) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        BRepAlgoAPI_Common maker;
        return run(maker, std::span{&first, 1}, std::span{&second, 1},
                   core::phrase("Message", "the intersection"),
                   core::phrase("Message", "the solids do not overlap"), interrupt, contact);
    });
}

}  // namespace lilivy::geometry
