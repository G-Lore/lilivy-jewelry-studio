// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/gem.hpp"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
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
#include <gp_Dir.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <map>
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

/// How far, relative to the gem's, the volume a solid encloses may be from it
/// and the solid still be the gem's: both integrate the same planar faces,
/// so only the kernel's rounding parts them, far below this.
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
