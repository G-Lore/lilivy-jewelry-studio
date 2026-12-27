// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/sweep.hpp"

#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepFill_TypeOfContact.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRep_Tool.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax1.hxx>
#include <gp_Vec.hxx>

#include <cmath>
#include <cstddef>
#include <expected>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"
#include "valid.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

/// `shape` as the wire it must be, or `InvalidArgument` naming it `what`. A
/// lone edge is a curve too, as a wire of one edge.
std::expected<TopoDS_Wire, GeometryError> as_curve(const core::Message& what, const Shape& shape) {
    const TopoDS_Shape& occt = detail::ShapeAccess::occt(shape);
    switch (occt.ShapeType()) {
        case TopAbs_WIRE:
            return TopoDS::Wire(occt);
        case TopAbs_EDGE:
            return BRepBuilderAPI_MakeWire{TopoDS::Edge(occt)}.Wire();
        default:
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "%1 must be a curve"), what);
    }
}

/// Every one of `shapes` as a curve, named `numbered` ("section %1") with its
/// place in the list; with `cap`, each must also be closed.
std::expected<std::vector<TopoDS_Wire>, GeometryError> as_curves(core::TextFor<1> numbered,
                                                                 std::span<const Shape> shapes,
                                                                 bool cap) {
    std::vector<TopoDS_Wire> wires;
    wires.reserve(shapes.size());
    for (std::size_t index = 0; index < shapes.size(); ++index) {
        const core::Message name{numbered, index + 1};
        auto wire = as_curve(name, shapes[index]);
        if (!wire) {
            return std::unexpected{std::move(wire).error()};
        }
        if (cap && !BRep_Tool::IsClosed(*wire)) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "%1 must be closed to make a solid"), name);
        }
        wires.push_back(*std::move(wire));
    }
    return wires;
}

/// Whether `wire`, a closed one, lies in a plane.
bool lies_in_a_plane(const TopoDS_Wire& wire) {
    return BRepBuilderAPI_MakeFace{wire, true}.IsDone();  // A plane only.
}

/// Refuses `wire`, named `what`, unless it bounds a flat face: closed, and
/// in a plane, which `purpose` ("to make a solid") needs.
std::expected<void, GeometryError> check_flat(const core::Message& what, const TopoDS_Wire& wire,
                                              core::TextFor<0> purpose) {
    if (!BRep_Tool::IsClosed(wire)) {
        return detail::fail(GeometryErrorKind::InvalidArgument,
                            core::marked("Message", "%1 must be closed %2"), what, purpose);
    }
    if (!lies_in_a_plane(wire)) {
        return detail::fail(GeometryErrorKind::InvalidArgument,
                            core::marked("Message", "%1 must lie in a plane %2"), what, purpose);
    }
    return {};
}

/// What `extrude` and `revolve` move: `wire` itself, or with `cap` the flat
/// face it bounds, which `check_flat` has accepted.
TopoDS_Shape base_of(const TopoDS_Wire& wire, bool cap) {
    if (!cap) {
        return wire;
    }
    return BRepBuilderAPI_MakeFace{wire, true}.Face();
}

/// `profile` as a curve, refused with `cap` unless it bounds a flat face.
std::expected<TopoDS_Wire, GeometryError> profile_of(const Shape& profile, bool cap) {
    auto wire = as_curve(core::phrase("Message", "the profile"), profile);
    if (wire && cap) {
        if (auto flat = check_flat(core::phrase("Message", "the profile"), *wire,
                                   core::phrase("Message", "to make a solid"));
            !flat) {
            return std::unexpected{std::move(flat).error()};
        }
    }
    return wire;
}

/// `made`, if `valid` accepts it and, with `cap`, it encloses a volume: a
/// capped profile moved within its own plane makes a valid solid of none.
std::expected<Shape, GeometryError> valid_moved(const TopoDS_Shape& made, const core::Message& what,
                                                bool cap) {
    auto shape = detail::valid(made, what);
    if (!shape || !cap) {
        return shape;
    }
    const auto enclosed = volume(*shape);
    if (!enclosed) {
        return std::unexpected{enclosed.error()};
    }
    // A cube one modeling tolerance on a side.
    const double least =
        kModelingTolerance.value() * kModelingTolerance.value() * kModelingTolerance.value();
    if (*enclosed < least) {
        return detail::fail(GeometryErrorKind::InvalidArgument,
                            core::marked("Message",
                                         "%1 encloses no volume: the profile moves within "
                                         "its own plane"),
                            what);
    }
    return shape;
}

/// The sweep `maker` was set up for, built, and capped into a solid with
/// `cap`.
std::expected<Shape, GeometryError> swept(BRepOffsetAPI_MakePipeShell& maker, bool cap) {
    maker.Build();
    if (!maker.IsDone()) {
        return detail::fail(
            GeometryErrorKind::KernelFailure,
            core::marked("Message", "the profiles could not be swept along the rail"));
    }
    if (cap && !maker.MakeSolid()) {
        return detail::fail(GeometryErrorKind::KernelFailure,
                            core::marked("Message", "the sweep could not be closed into a solid"));
    }
    return detail::valid(maker.Shape(), core::phrase("Message", "the sweep"));
}

}  // namespace

bool is_flat_closed_curve(const Shape& shape) noexcept {
    return detail::guarded([&]() -> std::expected<bool, GeometryError> {
               return as_curve(core::phrase("Message", "the shape"), shape)
                   .transform([](const TopoDS_Wire& wire) {
                       return BRep_Tool::IsClosed(wire) && lies_in_a_plane(wire);
                   });
           })
        .value_or(false);
}

std::expected<Shape, GeometryError> extrude(const Shape& profile, const core::Vector3& along,
                                            bool cap) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        auto direction = detail::to_direction(core::phrase("Message", "the direction"), along);
        if (!direction) {
            return std::unexpected{std::move(direction).error()};
        }
        if (auto checked =
                detail::check_length(core::phrase("Message", "the distance"),
                                     core::Millimetres{std::hypot(along.x, along.y, along.z)});
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        const auto wire = profile_of(profile, cap);
        if (!wire) {
            return std::unexpected{wire.error()};
        }
        BRepPrimAPI_MakePrism prism{base_of(*wire, cap), gp_Vec{along.x, along.y, along.z}};
        if (!prism.IsDone()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the profile could not be extruded"));
        }
        return valid_moved(prism.Shape(), core::phrase("Message", "the extrusion"), cap);
    });
}

std::expected<Shape, GeometryError> revolve(const Shape& profile, const core::Point3& axis_point,
                                            const core::Vector3& axis, double degrees,
                                            bool cap) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        constexpr double kFullTurn = 360.0;
        constexpr double kHalfTurn = 180.0;  // Degrees in pi radians.
        if (!std::isfinite(degrees) || degrees <= 0.0 || degrees > kFullTurn) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message",
                             "the angle must be above 0 and at most 360 degrees, not %1"),
                degrees);
        }
        if (auto checked =
                detail::check_point(core::phrase("Message", "the axis point"), axis_point);
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        auto direction = detail::to_direction(core::phrase("Message", "the axis"), axis);
        if (!direction) {
            return std::unexpected{std::move(direction).error()};
        }
        const auto wire = profile_of(profile, cap);
        if (!wire) {
            return std::unexpected{wire.error()};
        }
        const TopoDS_Shape base = base_of(*wire, cap);
        const gp_Ax1 turned_about{detail::to_gp(axis_point), *direction};
        // A full turn has its own form, which closes the result on itself.
        BRepPrimAPI_MakeRevol revolution =
            degrees == kFullTurn
                ? BRepPrimAPI_MakeRevol{base, turned_about}
                : BRepPrimAPI_MakeRevol{base, turned_about, degrees * std::numbers::pi / kHalfTurn};
        if (!revolution.IsDone()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the profile could not be revolved"));
        }
        return valid_moved(revolution.Shape(), core::phrase("Message", "the revolution"), cap);
    });
}

std::expected<Shape, GeometryError> sweep1(const Shape& rail, std::span<const Shape> profiles,
                                           bool cap) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (profiles.empty()) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "a sweep needs one profile or more"));
        }
        auto spine = as_curve(core::phrase("Message", "the rail"), rail);
        if (!spine) {
            return std::unexpected{std::move(spine).error()};
        }
        auto sections = as_curves(core::marked("Message", "profile %1"), profiles, cap);
        if (!sections) {
            return std::unexpected{std::move(sections).error()};
        }
        BRepOffsetAPI_MakePipeShell maker{*spine};
        maker.SetMode(false);  // Corrected Frenet.
        for (const TopoDS_Wire& section : *sections) {
            maker.Add(section);
        }
        return swept(maker, cap);
    });
}

std::expected<Shape, GeometryError> sweep2(const Shape& rail, const Shape& guide,
                                           const Shape& profile, bool cap) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        auto spine = as_curve(core::phrase("Message", "the first rail"), rail);
        if (!spine) {
            return std::unexpected{std::move(spine).error()};
        }
        auto auxiliary = as_curve(core::phrase("Message", "the second rail"), guide);
        if (!auxiliary) {
            return std::unexpected{std::move(auxiliary).error()};
        }
        auto section = as_curve(core::phrase("Message", "the profile"), profile);
        if (!section) {
            return std::unexpected{std::move(section).error()};
        }
        // The kernel makes this face itself and does not check that it
        // could: a profile that bounds none crashes it (OCCT 8.0.1,
        // BRepFill_PipeShell::Add), so it is refused here first.
        if (auto flat = check_flat(core::phrase("Message", "the profile"), *section,
                                   core::phrase("Message", "for a two-rail sweep"));
            !flat) {
            return std::unexpected{std::move(flat).error()};
        }
        BRepOffsetAPI_MakePipeShell maker{*spine};
        // Contact on the border is the kernel's automatic law: the profile
        // turns and scales so that its edge stays on the second rail. It
        // takes one profile; a second Add would replace the first.
        maker.SetMode(*auxiliary, true, BRepFill_ContactOnBorder);
        maker.Add(*section);
        return swept(maker, cap);
    });
}

std::expected<Shape, GeometryError> loft(std::span<const Shape> sections, bool cap) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        constexpr std::size_t kLeast = 2;
        if (sections.size() < kLeast) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message", "a loft needs two sections or more, not %1"),
                sections.size());
        }
        auto wires = as_curves(core::marked("Message", "section %1"), sections, cap);
        if (!wires) {
            return std::unexpected{std::move(wires).error()};
        }
        // The kernel cannot loft a closed section into an open one, and
        // says only that it failed.
        const bool closed = BRep_Tool::IsClosed(wires->front());
        for (std::size_t index = 1; index < wires->size(); ++index) {
            if (BRep_Tool::IsClosed(wires->at(index)) == closed) {
                continue;
            }
            if (closed) {
                return detail::fail(
                    GeometryErrorKind::InvalidArgument,
                    core::marked("Message", "section %1 must be closed like section 1"), index + 1);
            }
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "section %1 must be open like section 1"),
                                index + 1);
        }
        BRepOffsetAPI_ThruSections maker{cap};
        for (const TopoDS_Wire& wire : *wires) {
            maker.AddWire(wire);
        }
        maker.Build();
        if (!maker.IsDone()) {
            return detail::fail(
                GeometryErrorKind::KernelFailure,
                core::marked("Message", "no surface could be lofted through the sections"));
        }
        return detail::valid(maker.Shape(), core::phrase("Message", "the loft"));
    });
}

}  // namespace lilivy::geometry
