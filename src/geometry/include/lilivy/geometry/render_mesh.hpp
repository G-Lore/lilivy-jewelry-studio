// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <expected>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// The deflection a render is meshed to by default: half the display's, so
/// that the outline of a polished band shows no corners.
inline constexpr core::Millimetres kRenderDeflection{0.005};

/// The angle by default from one node to the next along a curved face of a
/// render mesh: what keeps a prong's small radius round, which the deflection
/// alone lets be coarse.
inline constexpr core::Degrees kRenderAngularDeflection{10.0};

/// The smallest angular deflection `render_mesh` takes, as `kDeflectionFloor`
/// is the smallest deflection: the triangles of a ball grow with the square of
/// one over the angle, and the kernel makes them all before they are counted.
inline constexpr core::Degrees kRenderAngleFloor{1.0};

/// The most triangles `render_mesh` returns for one shape.
inline constexpr std::size_t kRenderTriangleCap = 2'000'000;

/// How `render_mesh` meshes.
struct RenderMeshOptions {
    /// The furthest a triangle may lie from the true surface; at least
    /// `kDeflectionFloor`.
    core::Millimetres deflection = kRenderDeflection;
    /// The angle the surface may turn through from one node to the next
    /// along a curved face, on its edges and inside it; at least
    /// `kRenderAngleFloor` and at most 90 degrees. A triangle's long side,
    /// which crosses a step each way, can turn through about half as much
    /// again. The kernel makes no step shorter than a tenth of
    /// `deflection`, so a coarse one leaves a small radius fewer steps.
    core::Degrees angular_deflection = kRenderAngularDeflection;
};

/// Triangulates `shape` for a render, whose reflections show what a view's
/// shading hides: finer than `tessellate`, and with the normals of the true
/// surface rather than the mean of the triangles'. Two smooth faces that
/// meet have one normal along the edge between them, so no line shows
/// there.
///
/// The result keeps every `core::Mesh` guarantee, as `tessellate`'s does:
/// model space, triangles wound outward, positions of its own for each
/// face, and no face oriented internal or external. Each position's normal
/// is its face's surface's there, turned to the side the face's triangles
/// wind toward. At a cone's apex, which has another on every side, it is
/// the mean of those about it in that face, so two halves of a cone do not
/// agree there; and where a surface gives none at all, it is the triangles'
/// mean, as `tessellate`'s is. A planar face is flat, so a
/// gem's facets and an imported mesh's triangles stay so. A shape with no
/// faces gives an empty mesh.
///
/// Outward is what the shape's orientation says, as for `tessellate`: a solid
/// that is inside out gives a mesh that is. A crease inside one face, which a
/// spline surface can hold, has one normal per position and is shaded over
/// (#179).
///
/// The mesh is made on a copy: `shape` keeps the triangulation it had, or
/// none, and a mesh it was displayed with changes nothing here.
///
/// Refused as `InvalidArgument`: options out of range, and a shape of more
/// than `kRenderTriangleCap` triangles. `Cancelled` once `interrupt` is
/// stopped, which the kernel polls as it meshes and this polls between
/// faces; progress is reported into the stage the caller set.
[[nodiscard]] std::expected<core::Mesh, GeometryError> render_mesh(
    const Shape& shape, const RenderMeshOptions& options, const Interrupt& interrupt) noexcept;

}  // namespace lilivy::geometry
