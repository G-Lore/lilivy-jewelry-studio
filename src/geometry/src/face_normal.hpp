// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: which way a face looks at a point of it.

#include <Geom_Surface.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopoDS_Face.hxx>
#include <gp.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <optional>

namespace lilivy::geometry::detail {

/// The normal of `face`, whose surface is `surface` placed by `to_model`,
/// at (`u`, `v`), turned by the face's orientation and into model space;
/// none where the surface's derivatives there give it no normal.
[[nodiscard]] inline std::optional<gp_Dir> face_normal(const TopoDS_Face& face,
                                                       const Geom_Surface& surface,
                                                       const gp_Trsf& to_model, double u,
                                                       double v) {
    gp_Pnt at;
    gp_Vec along_u;
    gp_Vec along_v;
    surface.D1(u, v, at, along_u, along_v);
    gp_Vec normal = along_u.Crossed(along_v);
    if (!(normal.Magnitude() > gp::Resolution())) {
        return std::nullopt;
    }
    normal.Transform(to_model);
    const gp_Dir direction{normal};
    // A mirroring placement needs no turn here, unlike a mesh's winding:
    // the normal itself is mirrored, and so still points out.
    return face.Orientation() == TopAbs_REVERSED ? direction.Reversed() : direction;
}

}  // namespace lilivy::geometry::detail
