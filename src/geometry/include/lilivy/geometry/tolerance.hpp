// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "lilivy/core/units.hpp"

namespace lilivy::geometry {

/// The distance below which two points are the same point, and a length is
/// no length at all: a factory refuses a line between two points this close,
/// or a radius this small (ADR014).
///
/// One micrometre: a hundred times finer than the finest detail a jewel
/// carries (about 0.1 mm) and well below what casting reproduces, and ten
/// thousand times coarser than the kernel's own `Precision::Confusion()`
/// (1e-7 mm), so a shape the project accepts is never one the kernel
/// confuses with a point.
inline constexpr core::Millimetres kModelingTolerance{1e-3};

/// The smallest deflection `tessellate` and `display` take: one below it is
/// refused as `InvalidArgument`, not raised to it (ADR014). Finer meshes add
/// nothing a screen or a printer shows, and on a curved face the triangle
/// count grows without bound as the deflection shrinks.
inline constexpr core::Millimetres kDeflectionFloor{1e-3};

/// The smallest angular deflection a mesh is asked for, as `kDeflectionFloor`
/// is the smallest deflection: the triangles of a ball grow with the square of
/// one over the angle, and the kernel makes them all before they are counted.
inline constexpr core::Degrees kAngularDeflectionFloor{1.0};

/// The largest size a factory takes (a radius, a height, a side), and the
/// largest coordinate, so no point is further than this from 0 on any axis:
/// a metre, ten times anything a jeweller models (ADR014). It does not cap
/// the distance between two points, which the coordinates bound. With the floor it
/// bounds what meshing a curved face can cost, which grows with the face's
/// size over the deflection.
inline constexpr core::Millimetres kModelingExtent{1000.0};

}  // namespace lilivy::geometry
