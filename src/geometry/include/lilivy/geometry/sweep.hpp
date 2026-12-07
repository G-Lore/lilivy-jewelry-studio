// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <span>

#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

// The sweeps: each moves curves (what the factories of curves.hpp make)
// through space, and the surface they pass through is the result. A
// profile, a rail or a section must be a curve; any other shape, such as a
// solid, is rejected as `InvalidArgument` before the kernel is called.
//
// `cap` makes the result a solid: its open ends are closed with faces. It
// needs every profile or section closed, or is rejected as
// `InvalidArgument`, and lying in a plane: `extrude` and `revolve` reject
// one that does not as `InvalidArgument`, and for the others the kernel
// fails to close it. `extrude` and `revolve` also reject, as
// `InvalidArgument`, a capped result with no volume (a profile moved
// within its own plane). Without `cap` the result is a surface, open or
// not.
//
// The kernel checks what it made, and a shape it finds invalid (a profile
// that crosses the axis it turns about, or crosses itself and is capped)
// is a `KernelFailure`.

/// Whether `shape` is a curve that ends where it starts and lies in a
/// plane, as capping needs. A curve that also crosses itself passes, and
/// capping it fails.
[[nodiscard]] bool is_flat_closed_curve(const Shape& shape) noexcept;

/// `profile` moved in a straight line by `along`, which must be at least
/// `kModelingTolerance` and at most `kModelingExtent` long.
[[nodiscard]] std::expected<Shape, GeometryError> extrude(const Shape& profile,
                                                          const core::Vector3& along,
                                                          bool cap) noexcept;

/// `profile` turned `degrees` about the axis through `axis_point` along
/// `axis`, anticlockwise seen from the axis's tip (the right-hand rule).
/// `degrees` is in (0, 360]: 360 closes the turn on itself.
[[nodiscard]] std::expected<Shape, GeometryError> revolve(const Shape& profile,
                                                          const core::Point3& axis_point,
                                                          const core::Vector3& axis, double degrees,
                                                          bool cap) noexcept;

/// `profiles`, one or more, carried along `rail` from where they lie,
/// turning with it (a corrected Frenet frame) and blending from each to the
/// next. Each profile keeps its size.
[[nodiscard]] std::expected<Shape, GeometryError> sweep1(const Shape& rail,
                                                         std::span<const Shape> profiles,
                                                         bool cap) noexcept;

/// One profile carried along `rail` as `sweep1` carries it, but turned and
/// scaled as it goes so that its edge stays on a second rail, `guide`:
/// where the rails draw apart the profile grows, in proportion. The
/// profile must touch both rails where it lies, and, whether capped or
/// not, it must be closed and lie in a plane that crosses both.
[[nodiscard]] std::expected<Shape, GeometryError> sweep2(const Shape& rail, const Shape& guide,
                                                         const Shape& profile, bool cap) noexcept;

/// The smooth surface through `sections`, two or more, in order: all of
/// them closed, or all open.
[[nodiscard]] std::expected<Shape, GeometryError> loft(std::span<const Shape> sections,
                                                       bool cap) noexcept;

}  // namespace lilivy::geometry
