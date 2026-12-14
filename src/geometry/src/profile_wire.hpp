// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: a closed wire of lines and arcs through
// given corners (a ring's profile), with no sewing.

#include <TopoDS_Wire.hxx>

#include <optional>
#include <vector>

#include "lilivy/core/mesh.hpp"

namespace lilivy::geometry::detail {

/// A closed wire's corners, where each of its edges starts, and the middle
/// point of each edge that is an arc (none for a straight one), in order;
/// the last edge runs back to the first corner.
struct Corners {
    std::vector<core::Point3> points;
    std::vector<std::optional<core::Point3>> middles;
};

/// The closed wire round `corners`, made as a polyhedron's faces are: one
/// kernel vertex per corner, shared by the two edges that meet there, so
/// the wire is joined by construction. The caller has checked the corners
/// apart and each arc's three points off one line. A null wire if the
/// kernel cannot make an edge. (A plain shape, not an `expected`, in a
/// source of its own: the analyzer's NewDelete check misreads the kernel's
/// reference count otherwise, a false positive.) Call it inside `guarded`.
[[nodiscard]] TopoDS_Wire wire_round(const Corners& corners);

}  // namespace lilivy::geometry::detail
