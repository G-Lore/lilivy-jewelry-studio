// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/gem.hpp"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <NCollection_IndexedMap.hxx>
#include <Precision.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <gp_Dir.hxx>
#include <gp_GTrsf.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <map>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"
#include "valid.hpp"

namespace lilivy::geometry {

namespace {

gp_Pnt to_pnt(const core::Point3& point) { return {point.x, point.y, point.z}; }

gp_Dir to_dir(const core::Vector3& vector) { return {vector.x, vector.y, vector.z}; }

/// What carries a gem's own frame to where `frame` places it.
gp_Trsf placement_of(const core::Frame& frame) {
    gp_Trsf placement;
    placement.SetDisplacement(gp_Ax3{},
                              gp_Ax3{to_pnt(frame.origin()), to_dir(frame.z()), to_dir(frame.x())});
    return placement;
}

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
        BRepBuilderAPI_Transform placed{dome, placement_of(gem.frame()), true};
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

/// Whether `shape`, brought back to `gem`'s own frame, spans its dome
/// `cap`: from −length / 2 to length / 2 along x, −width / 2 to width / 2
/// along y, and from its base at 0 to its height along z.
bool spans_dome(const Shape& shape, const core::Gem& gem, const core::Dome& cap) {
    BRepBuilderAPI_Transform local{detail::ShapeAccess::occt(shape),
                                   placement_of(gem.frame()).Inverted(), true};
    Bnd_Box box;
    BRepBndLib::AddOptimal(local.Shape(), box, /*useTriangulation=*/false,
                           /*useShapeTolerance=*/false);
    if (box.IsVoid()) {
        return false;
    }
    std::array<double, 3> least{};
    std::array<double, 3> most{};
    box.Get(least[0], least[1], least[2], most[0], most[1], most[2]);
    const std::array<double, 3> expected_least{-cap.length / 2.0, -cap.width / 2.0, 0.0};
    const std::array<double, 3> expected_most{cap.length / 2.0, cap.width / 2.0, cap.height};
    const double slack = kDomeBounds * cap.length;
    for (std::size_t axis = 0; axis < least.size(); ++axis) {
        if (std::abs(least.at(axis) - expected_least.at(axis)) > slack ||
            std::abs(most.at(axis) - expected_most.at(axis)) > slack) {
            return false;
        }
    }
    return true;
}

/// How far, relative to the gem's, the volume a solid encloses may be from it
/// and the solid still be the gem's: for a faceted gem both integrate the
/// same planar faces, so only the kernel's rounding parts them; for a
/// cabochon the kernel's adaptive integration, held to 1e-9 (`volume`),
/// meets the cap's closed form. Both far below this.
constexpr double kVolumeAgreement = 1e-6;

/// The plane of `face`, facing the way its positions wind (counter-clockwise
/// seen from the side its normal points to), through their centroid; none
/// if they enclose no area. Newell's method, which averages every edge's
/// part of the normal, so that rounding in one position does not tilt it.
std::optional<gp_Pln> plane_of(const core::Polyhedron& polyhedron,
                               const std::vector<std::uint32_t>& face) {
    double centre_x = 0.0;
    double centre_y = 0.0;
    double centre_z = 0.0;
    for (const std::uint32_t index : face) {
        const core::Point3& point = polyhedron.positions.at(index);
        centre_x += point.x;
        centre_y += point.y;
        centre_z += point.z;
    }
    const auto corners = static_cast<double>(face.size());
    const core::Point3 centre{
        .x = centre_x / corners, .y = centre_y / corners, .z = centre_z / corners};
    double normal_x = 0.0;
    double normal_y = 0.0;
    double normal_z = 0.0;
    for (std::size_t at = 0; at < face.size(); ++at) {
        const core::Point3& here = polyhedron.positions.at(face[at]);
        const core::Point3& next = polyhedron.positions.at(face[(at + 1) % face.size()]);
        const double here_x = here.x - centre.x;
        const double here_y = here.y - centre.y;
        const double here_z = here.z - centre.z;
        const double next_x = next.x - centre.x;
        const double next_y = next.y - centre.y;
        const double next_z = next.z - centre.z;
        normal_x += (here_y * next_z) - (here_z * next_y);
        normal_y += (here_z * next_x) - (here_x * next_z);
        normal_z += (here_x * next_y) - (here_y * next_x);
    }
    if (std::hypot(normal_x, normal_y, normal_z) <= Precision::Confusion()) {
        return std::nullopt;
    }
    return gp_Pln{to_pnt(centre), gp_Dir{normal_x, normal_y, normal_z}};
}

}  // namespace

std::expected<Shape, GeometryError> make_gem(const core::Gem& gem) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (const std::optional<core::Dome> cap = core::dome(gem)) {
            const TopoDS_Shape solid = cabochon_solid(gem, *cap);
            if (solid.IsNull()) {
                return detail::fail(GeometryErrorKind::KernelFailure,
                                    "the cabochon could not be made");
            }
            return detail::valid(solid, "gem");
        }
        const core::Polyhedron polyhedron = core::facets(gem);
        const BRep_Builder builder;

        // One kernel vertex per position, one kernel edge per pair of
        // positions that faces share: each made once, and every face that
        // meets there holds the same one, so the faces are joined by
        // construction and nothing is left for sewing to guess.
        std::vector<TopoDS_Vertex> vertices(polyhedron.positions.size());
        for (std::size_t index = 0; index < vertices.size(); ++index) {
            builder.MakeVertex(vertices[index], to_pnt(polyhedron.positions[index]),
                               Precision::Confusion());
        }
        // Keyed by the lower index first; the edge runs from it to the higher.
        std::map<std::pair<std::uint32_t, std::uint32_t>, TopoDS_Edge> edges;
        const auto edge_between = [&](std::uint32_t from, std::uint32_t to) {
            const auto key = std::pair{std::min(from, to), std::max(from, to)};
            auto found = edges.find(key);
            if (found == edges.end()) {
                BRepBuilderAPI_MakeEdge made{vertices.at(key.first), vertices.at(key.second)};
                found = edges.emplace(key, made.Edge()).first;
            }
            // Along the face's winding: reversed where it runs high to low.
            return from < to ? found->second : TopoDS::Edge(found->second.Reversed());
        };

        TopoDS_Shell shell;
        builder.MakeShell(shell);
        for (std::size_t number = 0; number < polyhedron.faces.size(); ++number) {
            const std::vector<std::uint32_t>& face = polyhedron.faces[number];
            const std::optional<gp_Pln> plane = plane_of(polyhedron, face);
            if (!plane) {
                return detail::fail(GeometryErrorKind::KernelFailure,
                                    std::format("facet {} of the gem has no area", number));
            }
            TopoDS_Wire wire;
            builder.MakeWire(wire);
            for (std::size_t at = 0; at < face.size(); ++at) {
                builder.Add(wire, edge_between(face[at], face[(at + 1) % face.size()]));
            }
            wire.Closed(true);
            const BRepBuilderAPI_MakeFace made{*plane, wire, true};
            if (!made.IsDone()) {
                return detail::fail(GeometryErrorKind::KernelFailure,
                                    std::format("facet {} of the gem could not be made", number));
            }
            builder.Add(shell, made.Face());
        }
        shell.Closed(BRep_Tool::IsClosed(shell));

        TopoDS_Solid solid;
        builder.MakeSolid(solid);
        builder.Add(solid, shell);
        return detail::valid(solid, "gem");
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
            // which pins its place, which way up it is and its turn (an
            // oval's to within a fraction of a degree: a box changes with
            // the square of a small turn; a round's does not matter).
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

}  // namespace lilivy::geometry
