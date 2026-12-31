// SPDX-License-Identifier: GPL-3.0-or-later
#include "polyhedron_solid.hpp"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <ElSLib.hxx>
#include <Geom2d_Line.hxx>
#include <Geom_Plane.hxx>
#include <Precision.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Dir.hxx>
#include <gp_Dir2d.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Vec2d.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "make_handle.hpp"

namespace lilivy::geometry::detail {

namespace {

gp_Pnt to_pnt(const core::Point3& point) { return {point.x, point.y, point.z}; }

/// The plane of `face`, facing the way its positions wind (counter-clockwise
/// seen from the side its normal points to), through their centroid; none
/// if they enclose no area: if they lie within the kernel's confusion of one
/// line, however short (a melee cushion has facets a fraction of a micrometre
/// long). Newell's method, which averages every edge's
/// part of the normal, so that rounding in one position does not tilt it.
std::optional<gp_Pln> plane_of(std::span<const core::Point3> positions,
                               std::span<const std::uint32_t> face) {
    double centre_x = 0.0;
    double centre_y = 0.0;
    double centre_z = 0.0;
    for (const std::uint32_t index : face) {
        const core::Point3& point = positions[index];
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
    double longest = 0.0;
    for (std::size_t at = 0; at < face.size(); ++at) {
        const core::Point3& here = positions[face[at]];
        const core::Point3& next = positions[face[(at + 1) % face.size()]];
        const double here_x = here.x - centre.x;
        const double here_y = here.y - centre.y;
        const double here_z = here.z - centre.z;
        const double next_x = next.x - centre.x;
        const double next_y = next.y - centre.y;
        const double next_z = next.z - centre.z;
        normal_x += (here_y * next_z) - (here_z * next_y);
        normal_y += (here_z * next_x) - (here_x * next_z);
        normal_z += (here_x * next_y) - (here_y * next_x);
        longest = std::max(longest, std::hypot(next_x - here_x, next_y - here_y, next_z - here_z));
    }
    // The normal is as long as twice the area, a length by a length: over the
    // longest side, it is how wide the face is across it.
    if (std::hypot(normal_x, normal_y, normal_z) <= Precision::Confusion() * longest) {
        return std::nullopt;
    }
    return gp_Pln{to_pnt(centre), gp_Dir{normal_x, normal_y, normal_z}};
}

/// Planar faces over one set of positions, joined by construction: one
/// kernel vertex per position and one kernel edge per pair of positions
/// that faces share, each made once, so that every face meeting there
/// holds the same one and nothing is left for sewing to guess.
class FaceBuilder final {
public:
    explicit FaceBuilder(std::span<const core::Point3> positions) : positions_{positions} {
        vertices_.resize(positions.size());
        for (std::size_t index = 0; index < vertices_.size(); ++index) {
            builder_.MakeVertex(vertices_[index], to_pnt(positions[index]), Precision::Confusion());
        }
    }

    /// The face whose corners are `corners`, in winding order; a null face if
    /// they enclose no area, with `no_area` set, or if one is not a position
    /// or the kernel could not make it.
    [[nodiscard]] TopoDS_Face face(std::span<const std::uint32_t> corners, bool& no_area) {
        if (std::ranges::any_of(
                corners, [this](std::uint32_t index) { return index >= positions_.size(); })) {
            no_area = false;
            return {};
        }
        const std::optional<gp_Pln> plane = plane_of(positions_, corners);
        no_area = !plane;
        if (!plane) {
            return {};
        }
        TopoDS_Wire wire;
        builder_.MakeWire(wire);
        for (std::size_t at = 0; at < corners.size(); ++at) {
            builder_.Add(wire, edge_between(corners[at], corners[(at + 1) % corners.size()]));
        }
        wire.Closed(true);
        const BRepBuilderAPI_MakeFace made{*plane, wire, true};
        return made.IsDone() ? made.Face() : TopoDS_Face{};
    }

    /// The face of the triangle whose corners are `corners`, as `face`
    /// makes one, but built in place, with each edge's curve on the plane
    /// stored: a straight line, exact for corners that lie in the plane, as
    /// a triangle's do. Unstored, the kernel projects the edge onto the
    /// plane again each time a check asks for it, and checking a mesh's
    /// B-rep spent most of its time doing so.
    [[nodiscard]] TopoDS_Face triangle(std::span<const std::uint32_t> corners, bool& no_area) {
        if (corners.size() != 3 || std::ranges::any_of(corners, [this](std::uint32_t index) {
                return index >= positions_.size();
            })) {
            no_area = false;
            return {};
        }
        const std::optional<gp_Pln> plane = plane_of(positions_, corners);
        no_area = !plane;
        if (!plane) {
            return {};
        }
        TopoDS_Face made;
        builder_.MakeFace(made, make_handle<Geom_Plane>(*plane), Precision::Confusion());
        TopoDS_Wire wire;
        builder_.MakeWire(wire);
        for (std::size_t at = 0; at < corners.size(); ++at) {
            const std::uint32_t from = corners[at];
            const std::uint32_t to = corners[(at + 1) % corners.size()];
            const TopoDS_Edge edge = edge_between(from, to);
            // In the edge's own direction, lower index to higher, whichever
            // way the face runs along it.
            const gp_Pnt2d start = on_plane(*plane, std::min(from, to));
            const gp_Pnt2d end = on_plane(*plane, std::max(from, to));
            double first = 0.0;
            double last = 0.0;
            BRep_Tool::Range(edge, first, last);
            builder_.UpdateEdge(edge,
                                make_handle<Geom2d_Line>(start, gp_Dir2d{gp_Vec2d{start, end}}),
                                made, Precision::Confusion());
            builder_.Range(edge, made, first, last);
            builder_.Add(wire, edge);
        }
        wire.Closed(true);
        builder_.Add(made, wire);
        return made;
    }

    [[nodiscard]] const BRep_Builder& builder() const noexcept { return builder_; }

private:
    /// Where position `index` lies in the coordinates of `plane`.
    [[nodiscard]] gp_Pnt2d on_plane(const gp_Pln& plane, std::uint32_t index) const {
        double u = 0.0;
        double v = 0.0;
        ElSLib::Parameters(plane, to_pnt(positions_[index]), u, v);
        return {u, v};
    }

    /// The edge from `from` to `to`: made the first time a face asks for
    /// it, running from the lower index to the higher, and reversed for a
    /// face that winds the other way.
    TopoDS_Edge edge_between(std::uint32_t from, std::uint32_t to) {
        constexpr unsigned kHalf = 32;
        const std::uint32_t low = std::min(from, to);
        const std::uint32_t high = std::max(from, to);
        const std::uint64_t key = (std::uint64_t{low} << kHalf) | high;
        auto found = edges_.find(key);
        if (found == edges_.end()) {
            BRepBuilderAPI_MakeEdge made{vertices_.at(low), vertices_.at(high)};
            found = edges_.emplace(key, made.Edge()).first;
        }
        return from < to ? found->second : TopoDS::Edge(found->second.Reversed());
    }

    std::span<const core::Point3> positions_;
    BRep_Builder builder_;
    std::vector<TopoDS_Vertex> vertices_;
    std::unordered_map<std::uint64_t, TopoDS_Edge> edges_;
};

/// Why the face `number`, a `face_noun`, of `solid_name` is not there.
core::Message face_failure(core::TextFor<0> face_noun, std::size_t number,
                           core::TextFor<0> solid_name, bool no_area) {
    if (no_area) {
        return core::Message{core::marked("Message", "%1 %2 of %3 has no area"), face_noun, number,
                             solid_name};
    }
    return core::Message{core::marked("Message", "%1 %2 of %3 could not be made"), face_noun,
                         number, solid_name};
}

}  // namespace

TopoDS_Shape polyhedron_solid(const core::Polyhedron& polyhedron, core::TextFor<0> face_noun,
                              core::TextFor<0> solid_name, core::Message& failure) {
    FaceBuilder faces{polyhedron.positions};
    const BRep_Builder& builder = faces.builder();
    TopoDS_Shell shell;
    builder.MakeShell(shell);
    for (std::size_t number = 0; number < polyhedron.faces.size(); ++number) {
        bool no_area = false;
        const TopoDS_Face face = faces.face(polyhedron.faces[number], no_area);
        if (face.IsNull()) {
            failure = face_failure(face_noun, number, solid_name, no_area);
            return {};
        }
        builder.Add(shell, face);
    }
    shell.Closed(BRep_Tool::IsClosed(shell));

    TopoDS_Solid solid;
    builder.MakeSolid(solid);
    builder.Add(solid, shell);
    return solid;
}

TopoDS_Shape polyhedron_shape(const core::Mesh& mesh, std::span<const MeshBody> bodies,
                              core::TextFor<0> solid_name, core::Message& failure) {
    if (bodies.empty()) {
        failure = core::Message{core::marked("Message", "%1 has no triangle"), solid_name};
        return {};
    }
    FaceBuilder faces{mesh.positions};
    const BRep_Builder& builder = faces.builder();
    std::vector<TopoDS_Shape> made;
    made.reserve(bodies.size());
    for (const MeshBody& body : bodies) {
        TopoDS_Solid solid;
        if (body.closed) {
            builder.MakeSolid(solid);
        }
        for (const std::vector<std::uint32_t>& triangles : body.shells) {
            TopoDS_Shell shell;
            builder.MakeShell(shell);
            for (const std::uint32_t number : triangles) {
                bool no_area = false;
                const TopoDS_Face face = faces.triangle(mesh.triangles.at(number), no_area);
                if (face.IsNull()) {
                    failure = face_failure(core::phrase("Message", "triangle"), number, solid_name,
                                           no_area);
                    return {};
                }
                builder.Add(shell, face);
            }
            shell.Closed(BRep_Tool::IsClosed(shell));
            if (!body.closed) {
                made.emplace_back(shell);
                break;
            }
            builder.Add(solid, shell);
        }
        if (body.closed) {
            made.emplace_back(solid);
        }
    }
    if (made.size() == 1) {
        return made.front();
    }
    TopoDS_Compound compound;
    builder.MakeCompound(compound);
    for (const TopoDS_Shape& shape : made) {
        builder.Add(compound, shape);
    }
    return compound;
}

}  // namespace lilivy::geometry::detail
