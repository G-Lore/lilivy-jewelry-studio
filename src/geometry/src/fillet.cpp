// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/fillet.hpp"

#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRep_Tool.hxx>
#include <NCollection_IndexedDataMap.hxx>
#include <NCollection_IndexedMap.hxx>
#include <NCollection_List.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>

#include <algorithm>
#include <cstdint>
#include <expected>
#include <span>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"
#include "topology.hpp"
#include "valid.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

using ShapeList = NCollection_List<TopoDS_Shape>;
using EdgeMap = NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher>;
using EdgeFaces = NCollection_IndexedDataMap<TopoDS_Shape, ShapeList, TopTools_ShapeMapHasher>;

/// The kernel's edge map of `shape` and the faces each edge bounds: the
/// numbering `display` gives its edges, so an `EdgeId` is an index here,
/// less one (the maps count from 1).
struct Edges {
    EdgeMap map;
    EdgeFaces faces;
};

Edges edges_of(const TopoDS_Shape& shape) {
    Edges edges;
    TopExp::MapShapes(shape, TopAbs_EDGE, edges.map);
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, edges.faces);
    return edges;
}

/// The map indices of `ids`, each once and in increasing order, or why one
/// of them names no edge that can be rounded. The indices, not the edges,
/// so that no kernel handle travels inside `std::expected` (the analyzer
/// cannot follow its reference count there).
std::expected<std::vector<int>, GeometryError> indices_of(std::span<const EdgeId> ids,
                                                          const Edges& edges) {
    if (ids.empty()) {
        return detail::fail(GeometryErrorKind::InvalidArgument,
                            core::marked("Message", "pick one edge or more"));
    }
    const auto count = static_cast<std::uint32_t>(edges.map.Extent());
    std::vector<int> indices;
    indices.reserve(ids.size());
    for (const EdgeId id : ids) {
        if (id.value() >= count) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message", "the shape has no edge %1: it has %2 edges"), id.value(),
                count);
        }
        const int index = static_cast<int>(id.value()) + 1;
        const TopoDS_Edge& edge = TopoDS::Edge(edges.map.FindKey(index));
        const int found = edges.faces.FindIndex(edge);
        const bool seam = found > 0 && detail::is_seam(edge, edges.faces.FindFromIndex(found));
        if (BRep_Tool::Degenerated(edge) || seam) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message", "edge %1 is a seam or a point, not a drawn edge"),
                id.value());
        }
        indices.push_back(index);
    }
    std::ranges::sort(indices);
    const auto repeated = std::ranges::unique(indices);
    indices.erase(repeated.begin(), repeated.end());
    return indices;
}

/// Checks `solid` and `size`, then gives the map indices of `ids`.
std::expected<std::vector<int>, GeometryError> checked(const TopoDS_Shape& solid,
                                                       std::span<const EdgeId> ids,
                                                       const Edges& edges, core::TextFor<0> size,
                                                       core::Millimetres length) {
    if (!detail::is_solids(solid)) {
        return detail::fail(GeometryErrorKind::InvalidArgument,
                            core::marked("Message", "the shape must be a solid"));
    }
    if (auto valid_size = detail::check_length(size, length); !valid_size) {
        return std::unexpected{std::move(valid_size).error()};
    }
    return indices_of(ids, edges);
}

}  // namespace

std::expected<Shape, GeometryError> fillet(const Shape& solid, std::span<const EdgeId> edges,
                                           core::Millimetres radius) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        const TopoDS_Shape& occt = detail::ShapeAccess::occt(solid);
        const Edges numbered = edges_of(occt);
        const auto indices =
            checked(occt, edges, numbered, core::phrase("Message", "the radius"), radius);
        if (!indices) {
            return std::unexpected{indices.error()};
        }
        BRepFilletAPI_MakeFillet maker{occt};
        for (const int index : *indices) {
            maker.Add(radius.value(), TopoDS::Edge(numbered.map.FindKey(index)));
        }
        maker.Build();
        if (!maker.IsDone()) {
            // The kernel names the contours it could not round; a contour's
            // first edge is one of those given.
            if (maker.NbFaultyContours() > 0) {
                const TopoDS_Edge& faulty = maker.Edge(maker.FaultyContour(1), 1);
                const int index = numbered.map.FindIndex(faulty);
                if (index > 0) {
                    return detail::fail(GeometryErrorKind::KernelFailure,
                                        core::marked("Message", "the fillet failed at edge %1"),
                                        index - 1);
                }
            }
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the fillet failed"));
        }
        return detail::valid(maker.Shape(), core::phrase("Message", "the fillet"));
    });
}

std::expected<Shape, GeometryError> chamfer(const Shape& solid, std::span<const EdgeId> edges,
                                            core::Millimetres distance) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        const TopoDS_Shape& occt = detail::ShapeAccess::occt(solid);
        const Edges numbered = edges_of(occt);
        const auto indices =
            checked(occt, edges, numbered, core::phrase("Message", "the distance"), distance);
        if (!indices) {
            return std::unexpected{indices.error()};
        }
        BRepFilletAPI_MakeChamfer maker{occt};
        for (const int index : *indices) {
            maker.Add(distance.value(), TopoDS::Edge(numbered.map.FindKey(index)));
        }
        maker.Build();
        if (!maker.IsDone()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the chamfer failed"));
        }
        return detail::valid(maker.Shape(), core::phrase("Message", "the chamfer"));
    });
}

}  // namespace lilivy::geometry
