// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: `render_mesh` with its cap and the places
// where it looks for a stop open to a test. The public entry point runs with
// `kRenderTriangleCap` and no probe.

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>

#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/render_mesh.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry::detail {

/// A place where `render_mesh` looks for a stop, named by what comes next.
enum class RenderMeshCheck : std::uint8_t {
    /// Before the shape is copied.
    Copy,
    /// Just before the kernel meshes the copy: the kernel polls for the
    /// stop, and `render_mesh` looks again once it returns.
    Mesh,
    /// Before each face's triangles and normals are read.
    Face,
};

/// Told each place `render_mesh` reaches, just before it looks there: a
/// test requests the stop from it. Empty, it is not called.
using RenderMeshProbe = std::function<void(RenderMeshCheck)>;

/// `render_mesh`, refusing more than `cap` triangles and telling `probe`
/// each place it looks for a stop.
[[nodiscard]] std::expected<core::Mesh, GeometryError> render_mesh(
    const Shape& shape, const RenderMeshOptions& options, const Interrupt& interrupt,
    std::size_t cap, const RenderMeshProbe& probe) noexcept;

}  // namespace lilivy::geometry::detail
