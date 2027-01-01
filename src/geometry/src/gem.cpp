// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/gem.hpp"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <NCollection_IndexedMap.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp.hxx>
#include <gp_Ax2.hxx>
#include <gp_GTrsf.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "frame_placement.hpp"
#include "guarded.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "polyhedron_solid.hpp"
#include "shape_access.hpp"
#include "valid.hpp"

namespace lilivy::geometry {

namespace {

gp_Pnt to_pnt(const core::Point3& point) { return {point.x, point.y, point.z}; }

/// How far, against its length, a cabochon's solid may reach past its dome
/// in the gem's own frame, or fall short of it, and still be its dome: the
/// kernel bounds a stretched sphere's spline to well within this.
constexpr double kDomeBounds = 1e-6;

/// The solid of the cabochon `gem`, whose dome is `cap`: the kernel's
/// sphere between the base and the pole, which it makes by turning the
/// dome's arc about z and closes with a flat base; stretched along x for an
/// oval, the one transform that is not a similarity, kept here; then
/// placed at the gem's frame. A null shape if the kernel could not stretch
/// or place it. (A plain shape, not an `expected`: carrying a builder's
/// shape in one past the builder trips the analyzer's NewDelete check on
/// the kernel's reference count, a false positive.)
TopoDS_Shape cabochon_solid(const core::Gem& gem, const core::Dome& cap) {
    // `dome` at the gem's frame; null if it could not be placed.
    const auto placed_at_frame = [&gem](const TopoDS_Shape& dome) {
        BRepBuilderAPI_Transform placed{dome, detail::placement_of(gem.frame()), true};
        return placed.IsDone() ? placed.Shape() : TopoDS_Shape{};
    };
    // The sphere's centre lies this far below the base.
    const double below = cap.radius - cap.height;
    const gp_Ax2 axis{gp_Pnt{0.0, 0.0, -below}, gp::DZ(), gp::DX()};
    const double pole = std::numbers::pi / 2.0;
    BRepPrimAPI_MakeSphere sphere{axis, cap.radius, std::asin(below / cap.radius), pole};
    if (gem.cut() != core::Cut::OvalCabochon) {
        return placed_at_frame(sphere.Solid());
    }
    gp_GTrsf stretch;
    stretch.SetValue(1, 1, cap.length / cap.width);
    BRepBuilderAPI_GTransform stretched{sphere.Solid(), stretch, true};
    return stretched.IsDone() ? placed_at_frame(stretched.Shape()) : TopoDS_Shape{};
}

/// The box of `shape`, brought by `place`. (Apart from what reads it: an early
/// return while the moved shape is alive sends clang's analyzer's count of the
/// kernel's references astray, a false NewDelete report.)
Bnd_Box box_of(const TopoDS_Shape& shape, const gp_Trsf& place) {
    BRepBuilderAPI_Transform moved{shape, place, true};
    Bnd_Box box;
    BRepBndLib::AddOptimal(moved.Shape(), box, /*useTriangulation=*/false,
                           /*useShapeTolerance=*/false);
    return box;
}

/// Whether `box` is the one from −`half[0]` to `half[0]` along x, −`half[1]` to
/// `half[1]` along y and 0 to `height` along z, each side to within `slack`.
bool spans(const Bnd_Box& box, const std::array<double, 2>& half, double height, double slack) {
    if (box.IsVoid()) {
        return false;
    }
    std::array<double, 3> least{};
    std::array<double, 3> most{};
    box.Get(least[0], least[1], least[2], most[0], most[1], most[2]);
    const std::array<double, 3> expected_least{-half[0], -half[1], 0.0};
    const std::array<double, 3> expected_most{half[0], half[1], height};
    for (std::size_t axis = 0; axis < least.size(); ++axis) {
        if (std::abs(least.at(axis) - expected_least.at(axis)) > slack ||
            std::abs(most.at(axis) - expected_most.at(axis)) > slack) {
            return false;
        }
    }
    return true;
}

/// Whether `shape`, brought back to `gem`'s own frame, spans its dome `cap`:
/// from −length / 2 to length / 2 along x, −width / 2 to width / 2 along y,
/// and from its base at 0 to its height along z; and the same again turned an
/// eighth of a turn. The first box hardly changes with a small turn of an
/// oval, by its square, and the second changes with the turn itself: together
/// they hold its dome's points to well within a micrometre.
bool spans_dome(const Shape& shape, const core::Gem& gem, const core::Dome& cap) {
    const TopoDS_Shape& solid = detail::ShapeAccess::occt(shape);
    const gp_Trsf home = detail::placement_of(gem.frame()).Inverted();
    const double slack = kDomeBounds * cap.length;
    const double across = cap.length / 2.0;
    const double along = cap.width / 2.0;
    gp_Trsf eighth;
    constexpr double kEighthTurn = std::numbers::pi / 4.0;
    eighth.SetRotation(gp::OZ(), kEighthTurn);
    // An ellipse reaches this far along a line halfway between its axes.
    const double between = std::sqrt(((across * across) + (along * along)) / 2.0);
    return spans(box_of(solid, home), {across, along}, cap.height, slack) &&
           spans(box_of(solid, eighth * home), {between, between}, cap.height, slack);
}

/// How far, relative to the gem's, the volume a solid encloses may be from it
/// and the solid still be the gem's: for a faceted gem both integrate the
/// same planar faces, so only the kernel's rounding parts them; for a
/// cabochon the kernel's adaptive integration, held to 1e-9 (`volume`),
/// meets the cap's closed form. Both far below this.
constexpr double kVolumeAgreement = 1e-6;
/// The same for a solid of an earlier layout of the facets, and how far,
/// against its length, each side of its box may be from today's.
constexpr double kEarlierVolume = 0.1;
constexpr double kEarlierBounds = 1e-3;

}  // namespace

std::expected<Shape, GeometryError> make_gem(const core::Gem& gem) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (const std::optional<core::Dome> cap = core::dome(gem)) {
            const TopoDS_Shape solid = cabochon_solid(gem, *cap);
            if (solid.IsNull()) {
                return detail::fail(GeometryErrorKind::KernelFailure,
                                    core::marked("Message", "the cabochon could not be made"));
            }
            return detail::valid(solid, core::phrase("Message", "the gem"));
        }
        core::Message failure;
        const TopoDS_Shape solid =
            detail::polyhedron_solid(core::facets(gem), core::phrase("Message", "facet"),
                                     core::phrase("Message", "the gem"), failure);
        if (solid.IsNull()) {
            return detail::fail(GeometryErrorKind::KernelFailure, std::move(failure));
        }
        return detail::valid(solid, core::phrase("Message", "the gem"));
    });
}

std::expected<bool, GeometryError> is_solid_of(const Shape& shape, const core::Gem& gem) noexcept {
    if (!is_solids(shape)) {
        return false;
    }
    const auto enclosed = volume(shape);
    if (!enclosed) {
        return std::unexpected(enclosed.error());
    }
    return detail::guarded([&]() -> std::expected<bool, GeometryError> {
        if (const std::optional<core::Dome> cap = core::dome(gem)) {
            const double expected = core::volume(gem);
            // The volume, and where the dome reaches in the gem's frame,
            // which pins its place, which way up it is and its turn (a
            // round's does not matter).
            return std::abs(*enclosed - expected) <= expected * kVolumeAgreement &&
                   spans_dome(shape, gem, *cap);
        }
        const core::Polyhedron polyhedron = core::facets(gem);
        const double expected = core::volume(polyhedron);
        if (std::abs(*enclosed - expected) > expected * kVolumeAgreement) {
            return false;
        }
        // The volume alone would take a solid of the same size anywhere,
        // turned any way: its corners must also be the facets'.
        NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> corners;
        TopExp::MapShapes(detail::ShapeAccess::occt(shape), TopAbs_VERTEX, corners);
        if (std::cmp_not_equal(corners.Extent(), polyhedron.positions.size())) {
            return false;
        }
        std::vector<bool> matched(polyhedron.positions.size(), false);
        for (int corner = 1; corner <= corners.Extent(); ++corner) {
            const gp_Pnt at = BRep_Tool::Pnt(TopoDS::Vertex(corners.FindKey(corner)));
            bool found = false;
            for (std::size_t index = 0; index < matched.size() && !found; ++index) {
                found = !matched[index] && at.Distance(to_pnt(polyhedron.positions[index])) <=
                                               kModelingTolerance.value();
                matched[index] = matched[index] || found;
            }
            if (!found) {
                return false;
            }
        }
        return true;
    });
}

std::expected<bool, GeometryError> is_earlier_solid_of(const Shape& shape,
                                                       const core::Gem& gem) noexcept {
    if (!is_solids(shape) || core::dome(gem)) {
        return false;
    }
    const auto enclosed = volume(shape);
    if (!enclosed) {
        return std::unexpected(enclosed.error());
    }
    return detail::guarded([&]() -> std::expected<bool, GeometryError> {
        const core::Polyhedron polyhedron = core::facets(gem);
        const double expected = core::volume(polyhedron);
        if (std::abs(*enclosed - expected) > expected * kEarlierVolume) {
            return false;
        }
        const gp_Trsf home = detail::placement_of(gem.frame()).Inverted();
        Bnd_Box facets;
        for (const core::Point3& corner : polyhedron.positions) {
            facets.Add(to_pnt(corner).Transformed(home));
        }
        const Bnd_Box solid = box_of(detail::ShapeAccess::occt(shape), home);
        const double slack = kEarlierBounds * gem.size().length().value();
        return !solid.IsVoid() && solid.CornerMin().Distance(facets.CornerMin()) <= slack &&
               solid.CornerMax().Distance(facets.CornerMax()) <= slack;
    });
}

}  // namespace lilivy::geometry
