// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>

#include "lilivy/core/gem.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// The solid of `gem`: one planar face for each of its facets
/// (`core::facets`), placed at its frame, in model space.
///
/// Built, not sewn: each vertex of the polyhedron becomes one kernel
/// vertex and each edge one kernel edge, shared by the two faces that meet
/// there, so no tolerance decides which edges are one. The faces face out,
/// as the polyhedron winds them. A `KernelFailure` if the kernel finds the
/// result invalid; a gem that exists has nothing to refuse beforehand.
///
/// A cabochon, which has no facets, is its dome (`core::dome`): the
/// kernel's sphere between its base and its pole, a solid of revolution
/// with a flat base; an oval's stretched along its length by the kernel's
/// general transform, which turns the sphere into a spline surface. That
/// stretch is the one transform in the geometry layer that is not a
/// similarity, and it stays inside this function.
[[nodiscard]] std::expected<Shape, GeometryError> make_gem(const core::Gem& gem) noexcept;

/// Whether `shape` is the solid of `gem`, as `make_gem` makes it: a solid
/// whose vertices are the corners of the gem's facets, one for one, each
/// within the modeling tolerance, and that encloses their volume to one
/// part in a million. A cabochon's must enclose its dome's volume
/// (`core::volume`) as closely, and, brought back to the gem's frame,
/// reach as far as its dome along each axis to a millionth of its length.
/// What a gem's solid read from a file must be (ADR022): false for a solid
/// of another size, place or shape, and a `GeometryError` only if the
/// kernel cannot measure `shape`.
[[nodiscard]] std::expected<bool, GeometryError> is_solid_of(const Shape& shape,
                                                             const core::Gem& gem) noexcept;

/// Whether `shape` may be the solid that an earlier Lilivy, which laid the
/// facets of some cuts otherwise, made of `gem`: a solid as long, as wide
/// and as high as its facets in the gem's frame, to a thousandth of its
/// length, that encloses their volume to a tenth. The layouts so far differ
/// by 7 % at most. Never true of a cabochon, which has no facets.
[[nodiscard]] std::expected<bool, GeometryError> is_earlier_solid_of(const Shape& shape,
                                                                     const core::Gem& gem) noexcept;

}  // namespace lilivy::geometry
