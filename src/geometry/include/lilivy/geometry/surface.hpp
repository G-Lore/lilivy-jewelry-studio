// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <expected>
#include <optional>

#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// A point on a shape's faces and the surface normal there, of unit length.
struct SurfacePoint {
    core::Point3 point{};
    core::Vector3 normal{};
    /// The normal on the side its face is turned to in the shape, whatever
    /// side was asked for: `normal` or its reverse. The faces of one sheet are
    /// turned to one side of it, over its folds too. Outward on a solid.
    core::Vector3 face_normal{};
    /// Which of the shape's sheets its face is of, by a number of no other
    /// meaning: a shell, or a face in none. None for a face of a solid.
    std::optional<std::size_t> sheet;
};

/// The point of `shape`'s faces nearest `near`, and the normal there: where
/// a gem placed by a click on the display mesh sits exactly. The mesh lies
/// within the display deflection of the faces, so `near` is a mesh hit and
/// this the kernel's answer for it, computed once, when the gem is placed.
///
/// A face of a solid gives its outward normal (by the face's orientation);
/// a face of no solid, an open surface's, has no outside and gives the
/// normal on the side `toward_eye` points to, the side the click saw. Where
/// `near` is as near two faces (on an edge between them, to the modeling
/// tolerance), the face that turns more toward the eye wins. A seam is
/// inside one face, whose normal is the same on both sides of it, and a
/// sphere's pole or a cone's apex takes the normal its surface's derivatives
/// give there (the axis; the side's). Where the nearest faces give no
/// normal at the point, there is none: a farther face never stands in. A
/// shape placed by a mirror still gives its outward normal.
///
/// `InvalidArgument` for a point that is not finite, a direction toward the
/// eye with no length, and a shape with no faces (a curve); `KernelFailure`
/// if the kernel finds no nearest point or no normal.
[[nodiscard]] std::expected<SurfacePoint, GeometryError> surface_frame(
    const Shape& shape, const core::Point3& near, const core::Vector3& toward_eye) noexcept;

}  // namespace lilivy::geometry
