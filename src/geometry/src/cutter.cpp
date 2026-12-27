// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/cutter.hpp"

#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <TopoDS_Shape.hxx>
#include <gp.hxx>
#include <gp_Ax2.hxx>
#include <gp_Elips.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "frame_placement.hpp"
#include "guarded.hpp"
#include "lilivy/core/cutter.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "polyhedron_solid.hpp"
#include "valid.hpp"

namespace lilivy::geometry {

namespace {

// The helpers below return plain shapes, not `expected`s, and pass each
// builder's output straight into the next, with no early return between
// them: the analyzer's NewDelete check misreads the kernel's reference
// count otherwise, a false positive. A builder that could not build throws
// StdFail_NotDone from its `Shape()`, which `guarded` reports as a
// `KernelFailure`, and `detail::valid` refuses whatever else came out
// wrong.

/// `shape`, made in `gem`'s own frame, placed at its frame.
TopoDS_Shape placed_at(const core::Gem& gem, const TopoDS_Shape& shape) {
    BRepBuilderAPI_Transform placed{shape, detail::placement_of(gem.frame()), true};
    return placed.Shape();
}

/// The cutter `profile` makes for `gem`: the face it bounds in the plane
/// y = 0 (x the distance from the axis), the axis closing it, turned a full
/// turn about z; then placed.
TopoDS_Shape turned(const core::Gem& gem, const core::CutterProfile& profile) {
    BRepBuilderAPI_MakePolygon outline;
    for (const core::ProfilePoint& point : profile.points) {
        outline.Add(gp_Pnt{point.radius, 0.0, point.z});
    }
    outline.Close();
    const BRepBuilderAPI_MakeFace face{outline.Wire(), true};
    BRepPrimAPI_MakeRevol revolution{face.Face(), gp::OZ()};
    return placed_at(gem, revolution.Shape());
}

/// The upright prism from `low` to `high` on the ellipse `half_width`
/// across y and `stretch` times that along x.
TopoDS_Shape elliptic_prism(double half_width, double stretch, double low, double high) {
    const gp_Elips ellipse{gp_Ax2{gp_Pnt{0.0, 0.0, low}, gp::DZ(), gp::DX()}, half_width * stretch,
                           half_width};
    BRepBuilderAPI_MakeEdge edge{ellipse};
    BRepBuilderAPI_MakeWire wire{edge.Edge()};
    const BRepBuilderAPI_MakeFace face{wire.Wire(), true};
    BRepPrimAPI_MakePrism prism{face.Face(), gp_Vec{0.0, 0.0, high - low}};
    return prism.Shape();
}

/// The oval cabochon `gem`'s cutter: its profile (a cabochon's six
/// points: the top, the wall down to the floor, the hole down to its
/// bottom) stretched along x to the stone's length, made as what it is, an
/// elliptic prism for the wall on one for the hole, fused, then placed.
/// Not the turned profile stretched by a general transform: that would
/// make every face a spline, which the kernel's mesher handles less well
/// (a misaligned access on such a face under UBSan, #25's allocator), for
/// faces that are exactly planes and elliptic cylinders. A fuse that
/// reports errors gives a null shape, which `detail::valid` refuses.
TopoDS_Shape elliptic(const core::Gem& gem, const core::CutterProfile& profile) {
    const double stretch = gem.size().length().value() / gem.size().width().value();
    const std::vector<core::ProfilePoint>& at = profile.points;
    BRepAlgoAPI_Fuse fused{elliptic_prism(at.at(1).radius, stretch, at.at(2).z, at.at(1).z),
                           elliptic_prism(at.at(3).radius, stretch, at.at(4).z, at.at(3).z)};
    if (fused.HasErrors()) {
        return {};
    }
    return placed_at(gem, fused.Shape());
}

/// The closed polyhedron through `sections`, in the gem's own frame: the
/// top section's outline as the top face and the bottom one's as the
/// bottom face, and between each two sections a wall for each side.
///
/// Each section is the one above it scaled about the stone's axis
/// (`core::cutter_sections`), so a side's two edges, one in each section,
/// are parallel and its wall is one flat face: the ruled solid the
/// sections describe, exactly, with no spline surface in it. (A spline
/// face is one the kernel's mesher handles less well: a misaligned access
/// under UBSan, #25's allocator.)
core::Polyhedron walls_of(const std::vector<core::CutterSection>& sections) {
    const std::size_t count = sections.front().outline.points.size();
    core::Polyhedron made;
    for (const core::CutterSection& section : sections) {
        for (const core::Point2& point : section.outline.points) {
            made.positions.push_back({.x = point.x, .y = point.y, .z = section.z});
        }
    }
    const auto index = [count](std::size_t section, std::size_t at) {
        return static_cast<std::uint32_t>((section * count) + (at % count));
    };
    // The outlines run counter-clockwise seen from above: the top face as
    // they run, the bottom one the other way.
    std::vector<std::uint32_t> top;
    std::vector<std::uint32_t> bottom;
    for (std::size_t at = 0; at < count; ++at) {
        top.push_back(index(0, at));
        bottom.push_back(index(sections.size() - 1, count - 1 - at));
    }
    made.faces.push_back(std::move(top));
    made.faces.push_back(std::move(bottom));
    for (std::size_t section = 0; section + 1 < sections.size(); ++section) {
        for (std::size_t at = 0; at < count; ++at) {
            const std::uint32_t a0 = index(section, at);
            const std::uint32_t b0 = index(section, at + 1);
            const std::uint32_t a1 = index(section + 1, at);
            const std::uint32_t b1 = index(section + 1, at + 1);
            made.faces.push_back({a0, a1, b1, b0});
        }
    }
    return made;
}

/// The cutter of flat faces through `sections` for `gem` (`walls_of`),
/// placed; null if one of its faces could not be made, with `failure`
/// saying which.
TopoDS_Shape flat_walled(const core::Gem& gem, const std::vector<core::CutterSection>& sections,
                         core::Message& failure) {
    const TopoDS_Shape solid =
        detail::polyhedron_solid(walls_of(sections), core::phrase("Message", "face"),
                                 core::phrase("Message", "the cutter"), failure);
    return solid.IsNull() ? TopoDS_Shape{} : placed_at(gem, solid);
}

/// The cutter of `gem` made to `spec`, turned or of flat faces; null if
/// the gem has neither a profile nor sections, or a part came out null,
/// with `failure` saying why where it can.
TopoDS_Shape cutter_solid(const core::Gem& gem, const core::CutterSpec& spec,
                          core::Message& failure) {
    if (const std::optional<core::CutterProfile> profile = core::cutter_profile(gem, spec)) {
        return gem.cut() == core::Cut::OvalCabochon ? elliptic(gem, *profile)
                                                    : turned(gem, *profile);
    }
    if (const auto sections = core::cutter_sections(gem, spec)) {
        return flat_walled(gem, *sections, failure);
    }
    return {};
}

}  // namespace

std::expected<Shape, GeometryError> make_cutter(const core::Gem& gem,
                                                const core::CutterSpec& spec) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        core::Message failure;
        const TopoDS_Shape made = cutter_solid(gem, spec, failure);
        if (made.IsNull() && failure.empty()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the cutter could not be made"));
        }
        if (made.IsNull()) {
            return detail::fail(GeometryErrorKind::KernelFailure, std::move(failure));
        }
        return detail::valid(made, core::phrase("Message", "the cutter"));
    });
}

}  // namespace lilivy::geometry
