// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/surface.hpp"

#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepExtrema_SupportType.hxx>
#include <BRep_Tool.hxx>
#include <GeomLib_Tool.hxx>
#include <Geom_Surface.hxx>
#include <NCollection_IndexedDataMap.hxx>
#include <NCollection_List.hxx>
#include <Standard_Handle.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <expected>
#include <optional>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

/// How far from its surface, in millimetres, a point of a face's boundary
/// may lie for its surface parameters to be found: the kernel's own
/// tolerances are far below it.
constexpr double kOnSurface = 1e-3;

// A face's surface is lent by the face and read in place, never copied:
// a copied handle, released on an early return in this file's inlined
// code, sends the static analyzer's count of the kernel's reference-counted
// objects astray (a false clang-analyzer-cplusplus.NewDelete report). The
// kernel's own compiled functions do the rest.

/// The normal of `face`, whose surface is `surface` placed by `to_model`,
/// at (`u`, `v`), turned by the face's orientation and into model space;
/// none where the surface's derivatives there give it no normal.
std::optional<gp_Dir> face_normal(const TopoDS_Face& face, const Geom_Surface& surface,
                                  const gp_Trsf& to_model, double u, double v) {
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

/// A face's nearest point to the click, and the normal there if the
/// kernel gives one.
struct Candidate {
    double distance;
    gp_Pnt point;
    std::optional<gp_Dir> normal;
};

/// What `face` offers the click at `click`: its nearest point and the
/// normal there, outward if the face `bounds_a_solid`, else on the side
/// `eye` looks from; none if the kernel finds no point.
std::optional<Candidate> candidate_on(const TopoDS_Face& face, const TopoDS_Vertex& click,
                                      const gp_Dir& eye, bool bounds_a_solid) {
    const BRepExtrema_DistShapeShape nearest{click, face};
    if (!nearest.IsDone() || nearest.NbSolution() == 0) {
        return std::nullopt;
    }
    TopLoc_Location location;
    const Handle(Geom_Surface)& lent = BRep_Tool::Surface(face, location);
    if (lent.IsNull()) {
        return std::nullopt;
    }
    const gp_Trsf to_model = location.Transformation();
    const gp_Pnt point = nearest.PointOnShape2(1);
    double u = 0.0;
    double v = 0.0;
    // On the face's edge or corner the search gives no parameters: the
    // surface's own at the point are found instead, and where even those
    // fail the face offers the point without a normal.
    std::optional<gp_Dir> normal;
    if (nearest.SupportTypeShape2(1) == BRepExtrema_IsInFace) {
        nearest.ParOnFaceS2(1, u, v);
        normal = face_normal(face, *lent, to_model, u, v);
    } else if (GeomLib_Tool::Parameters(lent, point.Transformed(to_model.Inverted()), kOnSurface, u,
                                        v)) {
        normal = face_normal(face, *lent, to_model, u, v);
    }
    // An open surface has no outside: the side the click saw.
    if (normal && !bounds_a_solid && normal->Dot(eye) < 0.0) {
        normal->Reverse();
    }
    return Candidate{.distance = nearest.Value(), .point = point, .normal = normal};
}

}  // namespace

std::expected<SurfacePoint, GeometryError> surface_frame(const Shape& shape,
                                                         const core::Point3& near,
                                                         const core::Vector3& toward_eye) noexcept {
    return detail::guarded([&]() -> std::expected<SurfacePoint, GeometryError> {
        if (auto checked = detail::check_point(core::phrase("Message", "the point"), near);
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        const auto eye = detail::to_direction(
            core::phrase("Message", "the direction toward the eye"), toward_eye);
        if (!eye) {
            return std::unexpected{eye.error()};
        }
        const TopoDS_Shape& whole = detail::ShapeAccess::occt(shape);
        // Which faces bound a solid: those have an outside.
        NCollection_IndexedDataMap<TopoDS_Shape, NCollection_List<TopoDS_Shape>,
                                   TopTools_ShapeMapHasher>
            solids_of;
        TopExp::MapShapesAndAncestors(whole, TopAbs_FACE, TopAbs_SOLID, solids_of);

        const TopoDS_Vertex click = BRepBuilderAPI_MakeVertex{detail::to_gp(near)}.Vertex();
        std::vector<Candidate> candidates;
        bool any_face = false;
        // Explored from the whole shape, each face carries its orientation
        // within it, which says which side of a solid's face is outside.
        for (TopExp_Explorer explorer{whole, TopAbs_FACE}; explorer.More(); explorer.Next()) {
            any_face = true;
            const TopoDS_Face& face = TopoDS::Face(explorer.Current());
            const bool bounds_a_solid =
                solids_of.Contains(face) && !solids_of.FindFromKey(face).IsEmpty();
            if (auto candidate = candidate_on(face, click, *eye, bounds_a_solid)) {
                candidates.push_back(*candidate);
            }
        }
        if (!any_face) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "the shape has no faces to place on"));
        }
        if (candidates.empty()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "no point of the faces was found"));
        }
        // Of the faces as near as the nearest and with a normal there, the
        // one that turns most toward the eye: on an edge, the face the
        // click saw. A farther face never stands in for the nearest.
        const double least = std::ranges::min(candidates, {}, &Candidate::distance).distance;
        std::erase_if(candidates, [least](const Candidate& candidate) {
            return candidate.distance > least + kModelingTolerance.value() ||
                   !candidate.normal.has_value();
        });
        if (candidates.empty()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the surface has no normal at the point"));
        }
        const Candidate chosen =
            std::ranges::max(candidates, {}, [&eye](const Candidate& candidate) {
                return candidate.normal.value_or(eye->Reversed()).Dot(*eye);
            });
        const gp_Dir normal = chosen.normal.value_or(*eye);
        return SurfacePoint{
            .point = {.x = chosen.point.X(), .y = chosen.point.Y(), .z = chosen.point.Z()},
            .normal = {.x = normal.X(), .y = normal.Y(), .z = normal.Z()}};
    });
}

}  // namespace lilivy::geometry
