// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

// The curved solids. Each factory checks its inputs before the kernel is
// called and rejects, as `InvalidArgument`, a point with a coordinate that
// is not finite or is further from 0 than `kModelingExtent` (tolerance.hpp),
// an axis shorter than `kModelingTolerance` or not finite, and a length that
// is not finite, is shorter than `kModelingTolerance` or is longer than
// `kModelingExtent`. An axis gives a direction only: its length does not
// matter.

/// A solid ball of `radius` about `centre`.
[[nodiscard]] std::expected<Shape, GeometryError> make_sphere(const core::Point3& centre,
                                                              core::Millimetres radius) noexcept;

/// A solid cylinder of `radius` whose base is centred on `base` and which
/// rises `height` along `axis`.
[[nodiscard]] std::expected<Shape, GeometryError> make_cylinder(const core::Point3& base,
                                                                const core::Vector3& axis,
                                                                core::Millimetres radius,
                                                                core::Millimetres height) noexcept;

/// A solid cone, or a frustum, rising `height` along `axis` from a disc of
/// `base_radius` centred on `base` to a disc of `top_radius`. One radius may
/// be exactly 0, for a point; each other radius is a length, and the two
/// must differ by at least `kModelingTolerance` (two equal radii make a
/// cylinder: use `make_cylinder`).
[[nodiscard]] std::expected<Shape, GeometryError> make_cone(const core::Point3& base,
                                                            const core::Vector3& axis,
                                                            core::Millimetres base_radius,
                                                            core::Millimetres top_radius,
                                                            core::Millimetres height) noexcept;

/// A solid torus about `centre`, in the plane normal to `axis`: a tube of
/// `minor` radius whose centre line is a circle of `major` radius. `minor`
/// must be smaller than `major` by `kModelingTolerance` at least, or the
/// tube touches or crosses itself at the axis.
[[nodiscard]] std::expected<Shape, GeometryError> make_torus(const core::Point3& centre,
                                                             const core::Vector3& axis,
                                                             core::Millimetres major,
                                                             core::Millimetres minor) noexcept;

}  // namespace lilivy::geometry
