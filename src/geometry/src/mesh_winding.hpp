// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: which way the triangles of an imported
// mesh wind, and how many times a shell of them winds round a point
// (mesh_import.cpp).

#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "box_tree.hpp"
#include "lilivy/core/mesh.hpp"

namespace lilivy::geometry::detail {

/// Turns over, in `mesh`, the triangles of each of `shells` that wind against
/// the rest of it: where two triangles share an edge, each must run along it
/// the other way. Of the two ways a shell can then wind, it is left the way
/// most of its triangles did, or its first if they are even. A shell is the
/// indices of triangles joined edge to edge, each edge of exactly two, which
/// the mesh's every edge must be. A surface with one side only, which no
/// turning makes wind one way, is left as it is. The number turned.
[[nodiscard]] std::size_t wind_one_way(core::Mesh& mesh,
                                       std::span<const std::vector<std::uint32_t>> shells);

/// How many times a closed shell winds round a point, for many points: about
/// 1 inside a shell wound outward, -1 inside one wound inward, 0 outside. It
/// is the sum of the solid angles the triangles make at the point. Those of a
/// group of triangles far from it, next to the group's size, are taken
/// together as one small flat of their summed area, which moves the sum by a
/// few hundredths at most (Barill and others, "Fast winding numbers for soups and
/// clouds", 2018); so a point costs about the logarithm of their number.
class WindingNumber {
public:
    /// Of `shell`, the indices of a closed shell's triangles in `mesh`.
    WindingNumber(const core::Mesh& mesh, std::span<const std::uint32_t> shell);

    [[nodiscard]] double at(const gp_Pnt& eye) const;

private:
    struct Corners {
        gp_Pnt a;
        gp_Pnt b;
        gp_Pnt c;
    };

    /// The triangles of a node of the tree, seen from afar.
    struct Far {
        gp_Pnt middle;        ///< Their centroids', weighted by area.
        gp_Vec area;          ///< The sum of their normals, each as long as its area.
        double radius = 0.0;  ///< From `middle` to the furthest corner of the node's box.
    };

    std::vector<Corners> triangles_;
    BoxTree tree_;
    std::vector<Far> far_;
};

}  // namespace lilivy::geometry::detail
