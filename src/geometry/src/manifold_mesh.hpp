// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the only header that includes Manifold
// (ADR027), the mesh library that checks an imported mesh's closed shells
// and unites those that overlap. Built serially, with no thread of its own
// and no callback from another thread; every call into it is made inside
// `guarded`, as every call into the kernel is.

#include <manifold/manifold.h>

#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"

namespace lilivy::geometry::detail {

/// `shell`, a closed triangle mesh, as a Manifold, its triangles wound as
/// they are, with the modeling tolerance as Manifold's. Refused as
/// `InvalidArgument` if Manifold finds it is not a closed surface that
/// winds one way, in words that complete a sentence whose subject is the
/// shell ("is not closed, or does not wind one way").
[[nodiscard]] std::expected<manifold::Manifold, GeometryError> to_manifold(
    const core::Mesh& shell) noexcept;

/// The triangles of `solid`: its positions, and its triangles wound
/// outward, with no normals. A `KernelFailure` if Manifold's last operation
/// on it failed.
[[nodiscard]] std::expected<core::Mesh, GeometryError> from_manifold(
    const manifold::Manifold& solid) noexcept;

/// The union of `bodies`, closed meshes each wound outward: a body's
/// cavities are shells of its own mesh, wound inward, so that each body is
/// one Manifold and no cavity is taken out of another body. Refused as
/// `to_manifold` refuses a body; `Cancelled` once `interrupt` is stopped,
/// which is polled between the bodies and before the union.
[[nodiscard]] std::expected<core::Mesh, GeometryError> unite(std::span<const core::Mesh> bodies,
                                                             const Interrupt& interrupt) noexcept;

/// An intersection that measures several pairs of bodies at once: the volume
/// `body` shares with each of `others`, by index, whose boxes are all apart,
/// and the place of each among the pairs.
struct Batch {
    std::size_t body = 0;
    std::vector<std::size_t> others;
    std::vector<std::size_t> places;
};

/// `pairs` of indices into `boxes`, the bodies' boxes, sorted into batches:
/// each pair is asked of the one of its two bodies that is in more pairs, as
/// a ring is that holds many stones, with the others of that body whose boxes
/// are further from its own than the tolerance.
[[nodiscard]] std::vector<Batch> batches_of(std::span<const std::array<std::size_t, 2>> pairs,
                                            std::span<const core::Aabb> boxes);

/// For each pair of indices into `bodies`, as `unite` takes them, the volume
/// the two bodies share, in cubic millimetres: 0 for two that only touch or
/// do not meet. Each body is made a Manifold once, and the bodies that one
/// meets are intersected with it together where their boxes are apart, so
/// that a ring and its stones cost a few intersections and not one a stone.
/// Refused as `to_manifold`
/// refuses a body, or as `InvalidArgument` for an index past `bodies`;
/// `Cancelled` once `interrupt` is stopped, which is polled between intersections.
[[nodiscard]] std::expected<std::vector<double>, GeometryError> shared_volumes(
    std::span<const core::Mesh> bodies, std::span<const std::array<std::size_t, 2>> pairs,
    const Interrupt& interrupt) noexcept;

}  // namespace lilivy::geometry::detail
