// SPDX-License-Identifier: GPL-3.0-or-later
// Kernel B-splines copied into openNURBS's, and the copies made of a
// face's surface and its parameter curves, for the `.3dm` writer: a
// source of its own (rhino_out_parts.hpp says why).
#include <BRep_Tool.hxx>
#include <Geom2dConvert.hxx>
#include <Geom2d_BSplineCurve.hxx>
#include <Geom2d_Curve.hxx>
#include <Geom2d_TrimmedCurve.hxx>
#include <GeomConvert.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_Surface.hxx>
#include <NCollection_Array1.hxx>
#include <Standard_Handle.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Pnt.hxx>
#include <gp_Pnt2d.hxx>

#include <array>
#include <memory>

#include "make_handle.hpp"
#include "rhino_include.hpp"
#include "rhino_out_parts.hpp"

namespace lilivy::geometry::detail {

namespace {

constexpr int kSpace = 3;
constexpr int kPlane = 2;

/// openNURBS's knots of a curve or a surface direction, from
/// OpenCASCADE's flat ones (`order + count` of them): all but the first
/// and the last, which no point depends on and openNURBS leaves out.
template <typename SetKnot>
void set_knots(const NCollection_Array1<double>& flat, const SetKnot& set) {
    for (int index = flat.Lower() + 1; index < flat.Upper(); ++index) {
        set(index - flat.Lower() - 1, flat.Value(index));
    }
}

}  // namespace

bool nurbs_of(const Geom_BSplineCurve& curve, ON_NurbsCurve& nurbs) {
    const int count = curve.NbPoles();
    const bool rational = curve.IsRational();
    if (!nurbs.Create(kSpace, rational, curve.Degree() + 1, count)) {
        return false;
    }
    set_knots(curve.KnotSequence(), [&nurbs](int at, double knot) { nurbs.SetKnot(at, knot); });
    for (int index = 1; index <= count; ++index) {
        const gp_Pnt& pole = curve.Pole(index);
        const double weight = rational ? curve.Weight(index) : 1.0;
        const std::array<double, 4> point{pole.X() * weight, pole.Y() * weight, pole.Z() * weight,
                                          weight};
        nurbs.SetCV(index - 1, rational ? ON::homogeneous_rational : ON::not_rational,
                    point.data());
    }
    return nurbs.IsValid();
}

bool nurbs_of(const Geom2d_BSplineCurve& curve, ON_NurbsCurve& nurbs) {
    const int count = curve.NbPoles();
    const bool rational = curve.IsRational();
    if (!nurbs.Create(kPlane, rational, curve.Degree() + 1, count)) {
        return false;
    }
    set_knots(curve.KnotSequence(), [&nurbs](int at, double knot) { nurbs.SetKnot(at, knot); });
    for (int index = 1; index <= count; ++index) {
        const gp_Pnt2d& pole = curve.Pole(index);
        const double weight = rational ? curve.Weight(index) : 1.0;
        const std::array<double, 3> point{pole.X() * weight, pole.Y() * weight, weight};
        nurbs.SetCV(index - 1, rational ? ON::homogeneous_rational : ON::not_rational,
                    point.data());
    }
    return nurbs.IsValid();
}

bool nurbs_of(const Geom_BSplineSurface& surface, ON_NurbsSurface& nurbs) {
    const int rows = surface.NbUPoles();
    const int columns = surface.NbVPoles();
    const bool rational = surface.IsURational() || surface.IsVRational();
    if (!nurbs.Create(kSpace, rational, surface.UDegree() + 1, surface.VDegree() + 1, rows,
                      columns)) {
        return false;
    }
    set_knots(surface.UKnotSequence(),
              [&nurbs](int at, double knot) { nurbs.SetKnot(0, at, knot); });
    set_knots(surface.VKnotSequence(),
              [&nurbs](int at, double knot) { nurbs.SetKnot(1, at, knot); });
    for (int row = 1; row <= rows; ++row) {
        for (int column = 1; column <= columns; ++column) {
            const gp_Pnt& pole = surface.Pole(row, column);
            const double weight = rational ? surface.Weight(row, column) : 1.0;
            const std::array<double, 4> point{pole.X() * weight, pole.Y() * weight,
                                              pole.Z() * weight, weight};
            nurbs.SetCV(row - 1, column - 1, rational ? ON::homogeneous_rational : ON::not_rational,
                        point.data());
        }
    }
    return nurbs.IsValid();
}

/// The part of `curve`, a parameter curve, from `first` to `last`, as an
/// openNURBS curve in the plane, backwards where `reversed`. Null if it
/// cannot be made.
std::unique_ptr<ON_NurbsCurve> trim_curve(const opencascade::handle<Geom2d_Curve>& curve,
                                          double first, double last, bool reversed) {
    const opencascade::handle<Geom2d_BSplineCurve> part = Geom2dConvert::CurveToBSplineCurve(
        make_handle_as<Geom2d_Curve, Geom2d_TrimmedCurve>(curve, first, last));
    if (part.IsNull()) {
        return {};
    }
    if (part->IsPeriodic()) {
        part->SetNotPeriodic();
    }
    auto nurbs = std::make_unique<ON_NurbsCurve>();
    if (!nurbs_of(*part, *nurbs) || (reversed && !nurbs->Reverse())) {
        return {};
    }
    return nurbs;
}

/// The surface of `face`, a copy of its own, placed, as openNURBS's.
std::unique_ptr<ON_NurbsSurface> face_surface(const TopoDS_Face& face) {
    TopLoc_Location location;
    const opencascade::handle<Geom_Surface>& surface = BRep_Tool::Surface(face, location);
    opencascade::handle<Geom_BSplineSurface> copy =
        opencascade::handle<Geom_BSplineSurface>::DownCast(surface);
    copy = copy.IsNull() ? GeomConvert::SurfaceToBSplineSurface(surface)
                         : opencascade::handle<Geom_BSplineSurface>::DownCast(copy->Copy());
    if (copy.IsNull()) {
        return {};
    }
    if (copy->IsUPeriodic()) {
        copy->SetUNotPeriodic();
    }
    if (copy->IsVPeriodic()) {
        copy->SetVNotPeriodic();
    }
    if (!location.IsIdentity()) {
        copy->Transform(location.Transformation());
    }
    auto nurbs = std::make_unique<ON_NurbsSurface>();
    if (!nurbs_of(*copy, *nurbs)) {
        return {};
    }
    return nurbs;
}

}  // namespace lilivy::geometry::detail
