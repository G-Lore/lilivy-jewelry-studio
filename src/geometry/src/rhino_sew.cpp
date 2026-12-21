// SPDX-License-Identifier: GPL-3.0-or-later
// The faces of a brep sewn into its shape, apart from the faces' own
// building (rhino_brep.cpp): clang's analyzer, inlining that building into
// the loop below, reports each kernel shape it drops as freed memory used
// again, and it does not follow a call into another source.
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <ShapeFix_Shape.hxx>
#include <ShapeFix_Solid.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Shell.hxx>

#include <string>
#include <vector>

#include "make_handle.hpp"
#include "rhino_brep.hpp"
#include "rhino_include.hpp"

namespace lilivy::geometry::detail {

namespace {

/// `sewn` as solids, one per shell, oriented outward, if every face of it is
/// in a shell that closes; else `sewn` as it is. One face, which sewing
/// leaves a face, is a shell of its own: a sphere's closes on itself.
TopoDS_Shape solidify(const TopoDS_Shape& sewn) {
    const BRep_Builder builder;
    const auto fix = make_handle<ShapeFix_Solid>();
    if (sewn.ShapeType() == TopAbs_FACE) {
        TopoDS_Shell shell;
        builder.MakeShell(shell);
        builder.Add(shell, sewn);
        return BRep_Tool::IsClosed(shell) ? fix->SolidFromShell(shell) : sewn;
    }
    if (TopExp_Explorer{sewn, TopAbs_FACE, TopAbs_SHELL}.More()) {
        return sewn;  // A face in no shell: open.
    }
    std::vector<TopoDS_Shell> shells;
    for (TopExp_Explorer explorer{sewn, TopAbs_SHELL}; explorer.More(); explorer.Next()) {
        const TopoDS_Shell& shell = TopoDS::Shell(explorer.Current());
        if (!BRep_Tool::IsClosed(shell)) {
            return sewn;
        }
        shells.push_back(shell);
    }
    if (shells.empty()) {
        return sewn;
    }
    if (shells.size() == 1) {
        return fix->SolidFromShell(shells.front());
    }
    TopoDS_Compound solids;
    builder.MakeCompound(solids);
    for (const TopoDS_Shell& shell : shells) {
        builder.Add(solids, fix->SolidFromShell(shell));
    }
    return solids;
}

}  // namespace

TopoDS_Shape brep_shape(const ON_Brep& brep, const ON_Xform& placement, double tolerance,
                        std::string& failure) {
    if (brep.m_F.Count() == 0) {
        failure = "has no face";
        return {};
    }
    // A map that reverses space turns each surface's normal against the
    // material, so each face is turned back.
    const bool mirrored = placement.Determinant() < 0.0;
    BRepBuilderAPI_Sewing sewing{tolerance};
    for (int index = 0; index < brep.m_F.Count(); ++index) {
        const ON_BrepFace& on_face = brep.m_F[index];
        TopoDS_Face face = brep_face(brep, on_face, placement, tolerance, failure);
        if (face.IsNull()) {
            return {};
        }
        if (on_face.m_bRev != mirrored) {
            face.Reverse();
        }
        sewing.Add(face);
    }
    sewing.Perform();
    const TopoDS_Shape sewn = sewing.SewedShape();
    if (sewn.IsNull()) {
        failure = "has faces that cannot be sewn";
        return {};
    }
    const auto fix = make_handle<ShapeFix_Shape>(sewn);
    fix->SetPrecision(tolerance);
    fix->SetMaxTolerance(tolerance);
    fix->Perform();
    const TopoDS_Shape fixed = fix->Shape();
    return brep.IsSolid() ? solidify(fixed) : fixed;
}

}  // namespace lilivy::geometry::detail
