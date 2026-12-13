// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: where a gem's own frame is in model
// space, for the shapes made in that frame (a gem's dome, its cutter).

#include <gp_Ax3.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include "lilivy/core/frame.hpp"

namespace lilivy::geometry::detail {

/// What carries a gem's own frame to where `frame` places it.
[[nodiscard]] inline gp_Trsf placement_of(const core::Frame& frame) {
    gp_Trsf placement;
    placement.SetDisplacement(gp_Ax3{},
                              gp_Ax3{gp_Pnt{frame.origin().x, frame.origin().y, frame.origin().z},
                                     gp_Dir{frame.z().x, frame.z().y, frame.z().z},
                                     gp_Dir{frame.x().x, frame.x().y, frame.x().z}});
    return placement;
}

}  // namespace lilivy::geometry::detail
