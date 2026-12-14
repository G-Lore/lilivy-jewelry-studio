// SPDX-License-Identifier: GPL-3.0-or-later
#include "profile_wire.hpp"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRep_Builder.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <Precision.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>

#include <cstddef>
#include <optional>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "validate.hpp"

namespace lilivy::geometry::detail {

TopoDS_Wire wire_round(const Corners& corners) {
    const BRep_Builder builder;
    const std::size_t count = corners.points.size();
    std::vector<TopoDS_Vertex> vertices(count);
    for (std::size_t index = 0; index < count; ++index) {
        builder.MakeVertex(vertices[index], to_gp(corners.points[index]), Precision::Confusion());
    }
    TopoDS_Wire wire;
    builder.MakeWire(wire);
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t next = (index + 1) % count;
        const std::optional<core::Point3>& middle = corners.middles[index];
        if (middle.has_value()) {
            const GC_MakeArcOfCircle arc{to_gp(corners.points[index]), to_gp(*middle),
                                         to_gp(corners.points[next])};
            BRepBuilderAPI_MakeEdge made{arc.Value(), vertices[index], vertices[next]};
            if (!made.IsDone()) {
                return {};
            }
            builder.Add(wire, made.Edge());
        } else {
            BRepBuilderAPI_MakeEdge made{vertices[index], vertices[next]};
            if (!made.IsDone()) {
                return {};
            }
            builder.Add(wire, made.Edge());
        }
    }
    wire.Closed(true);
    return wire;
}

}  // namespace lilivy::geometry::detail
