// SPDX-License-Identifier: GPL-3.0-or-later
#include "polyhedron_solid.hpp"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Precision.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>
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
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/mesh.hpp"

namespace lilivy::geometry::detail {

namespace {

gp_Pnt to_pnt(const core::Point3& point) { return {point.x, point.y, point.z}; }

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

TopoDS_Shape polyhedron_solid(const core::Polyhedron& polyhedron, std::string_view face_noun,
                              std::string_view solid_name, std::string& failure) {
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
            failure = std::format("{} {} of {} has no area", face_noun, number, solid_name);
            return {};
        }
        TopoDS_Wire wire;
        builder.MakeWire(wire);
        for (std::size_t at = 0; at < face.size(); ++at) {
            builder.Add(wire, edge_between(face[at], face[(at + 1) % face.size()]));
        }
        wire.Closed(true);
        const BRepBuilderAPI_MakeFace made{*plane, wire, true};
        if (!made.IsDone()) {
            failure = std::format("{} {} of {} could not be made", face_noun, number, solid_name);
            return {};
        }
        builder.Add(shell, made.Face());
    }
    shell.Closed(BRep_Tool::IsClosed(shell));

    TopoDS_Solid solid;
    builder.MakeSolid(solid);
    builder.Add(solid, shell);
    return solid;
}

}  // namespace lilivy::geometry::detail
