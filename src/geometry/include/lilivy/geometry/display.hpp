// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// What the viewport draws of a shape: its faces as triangles and its edges
/// as lines; and the points a click can snap to on it.
struct Display {
    core::Mesh mesh;
    core::Wireframe edges;
    std::vector<core::SnapCandidate> snaps;
};

/// Meshes `shape` for display, its faces and its edges.
///
/// `mesh` is what `tessellate` gives for the same arguments, and whatever
/// `tessellate` rejects, `display` rejects the same way; reading the edges
/// can also fail, as a `KernelFailure`. `edges` holds one polyline for each
/// edge of the shape, in the
/// order the kernel's edge map numbers them, so an edge's index is its id:
/// - an edge that bounds a meshed face follows the face's triangles, so the
///   line lies on the drawn surface; an edge of a face that `tessellate`
///   leaves out (an internal one) is still drawn, along that face's
///   triangles;
/// - an edge on no face (a wire) is sampled to within `deflection`;
/// - a seam (an edge that closes one face onto itself, such as a cylinder's)
///   and a degenerated edge (a cone's apex) are not lines anyone drew, and
///   get an empty polyline.
///
/// `snaps` holds, found once here so that snapping needs no kernel call:
/// - an `End` at every vertex of an edge, and a `Point` at every vertex on
///   no edge;
/// - a `Mid` at the middle of every drawn edge, by its length (a closed
///   edge's is opposite its vertex);
/// - for an edge on a circle, a `Centre` at the circle's centre and a `Quad`
///   at each of its quadrant points the edge reaches: the four points where
///   the circle is furthest along the world X axis projected into its plane
///   (the world Y axis, for a circle square to X) and the axis square to it
///   in the plane.
///
/// Seams and degenerated edges offer no `Mid`, `Centre` or `Quad`.
///
/// `Cancelled` once `interrupt` is stopped, which is polled, and reported to,
/// while the faces are meshed.
[[nodiscard]] std::expected<Display, GeometryError> display(
    const Shape& shape, core::Millimetres deflection,
    const Interrupt& interrupt = Interrupt::never()) noexcept;

}  // namespace lilivy::geometry
