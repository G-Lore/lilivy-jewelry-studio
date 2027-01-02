// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the open edges of an imported mesh, before
// its triangles are sewn along them (mesh_import.cpp).

#include <cstddef>

#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/interrupt.hpp"

namespace lilivy::geometry::detail {

/// The most open edges of `mesh` that run along one stretch of a line, within
/// the modeling tolerance: 1 along the rim of a hole, 2 where two rims lie on
/// each other, as across a T-junction. Edges that only cross or meet at a
/// point do not count. Once it finds `enough` it returns that, and looks no
/// further; stopped through `interrupt`, it returns what it has found.
[[nodiscard]] std::size_t most_along_a_line(const core::Mesh& mesh, std::size_t enough,
                                            const Interrupt& interrupt);

}  // namespace lilivy::geometry::detail
