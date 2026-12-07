// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: questions about a kernel shape's topology
// that more than one operation asks.

#include <BRep_Tool.hxx>
#include <NCollection_List.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>

#include <algorithm>

namespace lilivy::geometry::detail {

/// Whether `shape` is solids and nothing else: one solid at least, and no
/// face, edge or vertex outside them.
[[nodiscard]] inline bool is_solids(const TopoDS_Shape& shape) {
    return TopExp_Explorer{shape, TopAbs_SOLID}.More() &&
           !TopExp_Explorer{shape, TopAbs_FACE, TopAbs_SOLID}.More() &&
           !TopExp_Explorer{shape, TopAbs_EDGE, TopAbs_FACE}.More() &&
           !TopExp_Explorer{shape, TopAbs_VERTEX, TopAbs_EDGE}.More();
}

/// Whether `edge` closes one of `faces`, the faces it bounds, onto itself:
/// the seam of a periodic surface, which the kernel stores but nobody drew.
[[nodiscard]] inline bool is_seam(const TopoDS_Edge& edge,
                                  const NCollection_List<TopoDS_Shape>& faces) {
    return std::ranges::any_of(faces, [&edge](const TopoDS_Shape& face) {
        return BRep_Tool::IsClosed(edge, TopoDS::Face(face));
    });
}

}  // namespace lilivy::geometry::detail
