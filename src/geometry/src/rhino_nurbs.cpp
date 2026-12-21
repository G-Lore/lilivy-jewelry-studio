// SPDX-License-Identifier: GPL-3.0-or-later
#include "rhino_nurbs.hpp"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRep_Builder.hxx>
#include <Geom2dAPI_Interpolate.hxx>
#include <Geom2d_BSplineCurve.hxx>
#include <Geom2d_Curve.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_Plane.hxx>
#include <Geom_Surface.hxx>
#include <NCollection_Array1.hxx>
#include <NCollection_Array2.hxx>
#include <NCollection_HArray1.hxx>
#include <Standard_Handle.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Ax3.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "make_handle.hpp"
#include "rhino_brep.hpp"
#include "rhino_include.hpp"

namespace lilivy::geometry::detail {

namespace {

/// Where a face's NURBS form is parameterised otherwise than the face, how
/// many points of each trim are mapped into the form's parameters, per span
/// of the trim's curve, and at most, for a cubic to pass through; and how
/// near two of them may be, in those parameters, before they are one.
constexpr int kSamplesPerSpan = 32;
constexpr int kMostSamples = 1024;
constexpr double kSampleSeparation = 1e-9;

/// A face's parameter step below which its plane has no direction: a face
/// of no area.
constexpr double kNoLength = 1e-12;

/// A knot vector as OpenCASCADE takes one: each distinct knot once, with
/// how many times it repeats.
struct Knots {
    NCollection_Array1<double> values;
    NCollection_Array1<int> multiplicities;
};

/// openNURBS's knots, `order + count - 2` of them, as OpenCASCADE's
/// `order + count`: openNURBS leaves out the first and the last, which no
/// point of the curve depends on, and they are added back as copies of
/// their neighbours. Nothing if a knot is not finite or the knots
/// decrease.
std::optional<Knots> knots_of(const std::vector<double>& knots) {
    if (knots.empty()) {
        return std::nullopt;
    }
    std::vector<double> flat;
    flat.reserve(knots.size() + 2);
    flat.push_back(knots.front());
    flat.insert(flat.end(), knots.begin(), knots.end());
    flat.push_back(knots.back());
    std::vector<double> values;
    std::vector<int> multiplicities;
    for (const double knot : flat) {
        if (!std::isfinite(knot) || (!values.empty() && knot < values.back())) {
            return std::nullopt;
        }
        if (!values.empty() && knot == values.back()) {
            ++multiplicities.back();
        } else {
            values.push_back(knot);
            multiplicities.push_back(1);
        }
    }
    const int count = static_cast<int>(values.size());
    Knots result{.values = NCollection_Array1<double>{1, count},
                 .multiplicities = NCollection_Array1<int>{1, count}};
    for (int index = 1; index <= count; ++index) {
        const auto at = static_cast<std::size_t>(index - 1);
        result.values.SetValue(index, values[at]);
        result.multiplicities.SetValue(index, multiplicities[at]);
    }
    return result;
}

std::vector<double> knots_in(const ON_NurbsCurve& curve) {
    std::vector<double> knots(static_cast<std::size_t>(std::max(curve.KnotCount(), 0)));
    for (std::size_t index = 0; index < knots.size(); ++index) {
        knots[index] = curve.Knot(static_cast<int>(index));
    }
    return knots;
}

std::vector<double> knots_in(const ON_NurbsSurface& surface, int direction) {
    std::vector<double> knots(static_cast<std::size_t>(std::max(surface.KnotCount(direction), 0)));
    for (std::size_t index = 0; index < knots.size(); ++index) {
        knots[index] = surface.Knot(direction, static_cast<int>(index));
    }
    return knots;
}

/// Whether `weight` is a weight a control point can have.
bool is_weight(double weight) { return std::isfinite(weight) && weight > 0.0; }

/// `surface` as OpenCASCADE's, its control points placed: exact for any
/// affine map, since a NURBS surface's points are affine combinations of
/// its control points. Null, with `failure` set, if it cannot be one.
opencascade::handle<Geom_Surface> bspline_surface(const ON_NurbsSurface& surface,
                                                  const ON_Xform& placement, std::string& failure) {
    const int rows = surface.CVCount(0);
    const int columns = surface.CVCount(1);
    const auto u_knots = knots_of(knots_in(surface, 0));
    const auto v_knots = knots_of(knots_in(surface, 1));
    if (surface.Dimension() != 3 || rows < 2 || columns < 2 || !u_knots || !v_knots) {
        failure = "has a face whose surface is not a NURBS surface in space";
        return {};
    }
    NCollection_Array2<gp_Pnt> poles{1, rows, 1, columns};
    NCollection_Array2<double> weights{1, rows, 1, columns};
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            ON_3dPoint point = ON_3dPoint::UnsetPoint;
            const double weight = surface.Weight(row, column);
            if (!surface.GetCV(row, column, point) || !point.IsValid() || !is_weight(weight)) {
                failure = "has a face with a control point that is not a point";
                return {};
            }
            poles.SetValue(row + 1, column + 1, placed(placement, point));
            weights.SetValue(row + 1, column + 1, weight);
        }
    }
    const int u_degree = surface.Order(0) - 1;
    const int v_degree = surface.Order(1) - 1;
    if (surface.IsRational()) {
        return make_handle_as<Geom_Surface, Geom_BSplineSurface>(
            poles, weights, u_knots->values, v_knots->values, u_knots->multiplicities,
            v_knots->multiplicities, u_degree, v_degree);
    }
    return make_handle_as<Geom_Surface, Geom_BSplineSurface>(
        poles, u_knots->values, v_knots->values, u_knots->multiplicities, v_knots->multiplicities,
        u_degree, v_degree);
}

/// The plane of `face`, a plane surface, placed by `placement`, which
/// keeps angles, with `map` set to how the face's parameters are the
/// plane's: its frame at the corner of the face's domain, its X axis along
/// the face's first parameter and its normal the face's own, so that the
/// trims keep their sense. Null if the face has no area.
opencascade::handle<Geom_Surface> plane_of(const ON_BrepFace& face, const ON_Xform& placement,
                                           SurfaceMap& map) {
    const ON_Interval along_s = face.Domain(0);
    const ON_Interval along_t = face.Domain(1);
    if (!along_s.IsIncreasing() || !along_t.IsIncreasing()) {
        return {};
    }
    const double s0 = along_s[0];
    const double t0 = along_t[0];
    const gp_Pnt corner = placed(placement, face.PointAt(s0, t0));
    const gp_Vec per_s =
        gp_Vec{corner, placed(placement, face.PointAt(along_s[1], t0))} / along_s.Length();
    const gp_Vec per_t =
        gp_Vec{corner, placed(placement, face.PointAt(s0, along_t[1]))} / along_t.Length();
    const gp_Vec normal = per_s.Crossed(per_t);
    if (per_s.Magnitude() <= kNoLength || normal.Magnitude() <= kNoLength * per_s.Magnitude()) {
        return {};
    }
    const gp_Ax3 frame{corner, gp_Dir{normal}, gp_Dir{per_s}};
    const gp_Vec x_axis{frame.XDirection()};
    const gp_Vec y_axis{frame.YDirection()};
    const double u_per_s = per_s.Dot(x_axis);
    const double u_per_t = per_t.Dot(x_axis);
    const double v_per_s = per_s.Dot(y_axis);
    const double v_per_t = per_t.Dot(y_axis);
    map = SurfaceMap{.terms = {-(u_per_s * s0) - (u_per_t * t0), u_per_s, u_per_t,
                               -(v_per_s * s0) - (v_per_t * t0), v_per_s, v_per_t},
                     .sampled = false};
    return make_handle_as<Geom_Surface, Geom_Plane>(frame);
}

/// The surface of `face` placed by `placement`, with `map` set to how the
/// face's parameters are its own. Null, with `failure` set, if it cannot
/// be built.
opencascade::handle<Geom_Surface> face_surface(const ON_BrepFace& face, const ON_Xform& placement,
                                               SurfaceMap& map, std::string& failure) {
    map = SurfaceMap{};
    if (ON_PlaneSurface::Cast(face.SurfaceOf()) != nullptr && placement.IsSimilarity() != 0) {
        failure = "has a planar face of no area";
        return plane_of(face, placement, map);
    }
    ON_NurbsSurface nurbs;
    const int form = face.GetNurbForm(nurbs, 0.0);
    if (form == 0) {
        failure = "has a face whose surface has no NURBS form";
        return {};
    }
    map.sampled = form != 1;
    return bspline_surface(nurbs, placement, failure);
}

/// The parameter curve of `trim` on `face`, whose NURBS form is sampled:
/// points of the trim mapped into the form's parameters by openNURBS, and a
/// cubic passed through them over `along`, from the trim's end where
/// `reversed`. Null if it cannot be made.
opencascade::handle<Geom2d_Curve> sampled_curve(const ON_BrepTrim& trim, const ON_BrepFace& face,
                                                const ON_Interval& along, bool reversed) {
    const ON_Interval own = trim.Domain();
    const int samples =
        std::clamp(trim.SpanCount() * kSamplesPerSpan, kSamplesPerSpan, kMostSamples);
    const auto points = make_handle<NCollection_HArray1<gp_Pnt2d>>(1, samples + 1);
    const auto parameters = make_handle<NCollection_HArray1<double>>(1, samples + 1);
    for (int index = 0; index <= samples; ++index) {
        const double fraction = static_cast<double>(index) / samples;
        const ON_3dPoint on_face =
            trim.PointAt(own.ParameterAt(reversed ? 1.0 - fraction : fraction));
        double u = 0.0;
        double v = 0.0;
        if (!on_face.IsValid() ||
            !face.GetNurbFormParameterFromSurfaceParameter(on_face.x, on_face.y, &u, &v)) {
            return {};
        }
        points->SetValue(index + 1, gp_Pnt2d{u, v});
        parameters->SetValue(index + 1, along.ParameterAt(fraction));
    }
    Geom2dAPI_Interpolate through{points, parameters, false, kSampleSeparation};
    through.Perform();
    if (!through.IsDone()) {
        return {};
    }
    // From the pointer, not the derived handle, in which MSVC finds two
    // conversions (C4927): the new handle shares the curve's count.
    return {through.Curve().get()};
}

/// The parameter curve of `trim` as its NURBS form, mapped by `map`; with
/// `onto`, reversed and parameterised over `onto`. Null if it cannot be
/// made.
opencascade::handle<Geom2d_Curve> mapped_curve(const ON_BrepTrim& trim, const SurfaceMap& map,
                                               const ON_Interval* onto) {
    ON_NurbsCurve nurbs;
    if (trim.GetNurbForm(nurbs, 0.0) == 0) {
        return {};
    }
    if (onto != nullptr && (!nurbs.Reverse() || !nurbs.SetDomain((*onto)[0], (*onto)[1]))) {
        return {};
    }
    const int count = nurbs.CVCount();
    const auto knots = knots_of(knots_in(nurbs));
    if (count < 2 || !knots) {
        return {};
    }
    const auto& [a, b, c, d, e, f] = map.terms;
    NCollection_Array1<gp_Pnt2d> poles{1, count};
    NCollection_Array1<double> weights{1, count};
    for (int index = 0; index < count; ++index) {
        ON_3dPoint point = ON_3dPoint::UnsetPoint;
        const double weight = nurbs.Weight(index);
        if (!nurbs.GetCV(index, point) || !point.IsValid() || !is_weight(weight)) {
            return {};
        }
        poles.SetValue(index + 1, gp_Pnt2d{a + (b * point.x) + (c * point.y),
                                           d + (e * point.x) + (f * point.y)});
        weights.SetValue(index + 1, weight);
    }
    const int degree = nurbs.Order() - 1;
    if (nurbs.IsRational()) {
        return make_handle_as<Geom2d_Curve, Geom2d_BSplineCurve>(poles, weights, knots->values,
                                                                 knots->multiplicities, degree);
    }
    return make_handle_as<Geom2d_Curve, Geom2d_BSplineCurve>(poles, knots->values,
                                                             knots->multiplicities, degree);
}

/// The parameter curve of `trim` on `face`, as `map` takes it. With
/// `onto`, the trim reversed and parameterised over `onto`, as the second
/// trim of a seam runs along its edge. Null, with `failure` set, if it
/// cannot be made.
opencascade::handle<Geom2d_Curve> parameter_curve(const ON_BrepTrim& trim, const ON_BrepFace& face,
                                                  const SurfaceMap& map, const ON_Interval* onto,
                                                  std::string& failure) {
    failure = "has a trim that cannot be followed on its face";
    const ON_Interval own = trim.Domain();
    const ON_Interval along = onto != nullptr ? *onto : own;
    if (!own.IsIncreasing() || !along.IsIncreasing()) {
        return {};
    }
    return map.sampled ? sampled_curve(trim, face, along, onto != nullptr)
                       : mapped_curve(trim, map, onto);
}

}  // namespace

gp_Pnt placed(const ON_Xform& placement, const ON_3dPoint& point) {
    const ON_3dPoint moved = placement * point;
    return gp_Pnt{moved.x, moved.y, moved.z};
}

void make_vertex(TopoDS_Vertex& vertex, const gp_Pnt& point, double tolerance) {
    BRep_Builder{}.MakeVertex(vertex, point, tolerance);
}

bool make_face(const ON_BrepFace& on_face, const ON_Xform& placement, double tolerance,
               TopoDS_Face& face, SurfaceMap& map, std::string& failure) {
    const auto surface = face_surface(on_face, placement, map, failure);
    if (surface.IsNull()) {
        return false;
    }
    BRep_Builder{}.MakeFace(face, surface, tolerance);
    return true;
}

bool add_trim_curve(const ON_BrepTrim& trim, const ON_BrepFace& on_face, const SurfaceMap& map,
                    const TopoDS_Face& face, const TopoDS_Edge& edge, double tolerance,
                    std::string& failure) {
    const auto curve = parameter_curve(trim, on_face, map, nullptr, failure);
    if (curve.IsNull()) {
        return false;
    }
    BRep_Builder{}.UpdateEdge(edge, curve, face, tolerance);
    return true;
}

bool add_seam_curves(const ON_BrepTrim& first, const ON_BrepTrim& second,
                     const ON_BrepFace& on_face, const SurfaceMap& map, const TopoDS_Face& face,
                     const TopoDS_Edge& edge, double tolerance, std::string& failure) {
    const ON_Interval along = first.Domain();
    const auto one = parameter_curve(first, on_face, map, nullptr, failure);
    const auto other = parameter_curve(second, on_face, map, &along, failure);
    if (one.IsNull() || other.IsNull()) {
        return false;
    }
    BRep_Builder{}.UpdateEdge(edge, one, other, face, tolerance);
    return true;
}

TopoDS_Shape curve_shape(const ON_NurbsCurve& curve, std::string& failure) {
    failure = "is a curve that cannot be followed";
    const int count = curve.CVCount();
    const auto knots = knots_of(knots_in(curve));
    if (count < 2 || !knots || curve.Dimension() < 2 || curve.Dimension() > 3) {
        return {};
    }
    NCollection_Array1<gp_Pnt> poles{1, count};
    NCollection_Array1<double> weights{1, count};
    for (int index = 0; index < count; ++index) {
        ON_3dPoint point = ON_3dPoint::UnsetPoint;
        const double weight = curve.Weight(index);
        if (!curve.GetCV(index, point) || !point.IsValid() || !is_weight(weight)) {
            return {};
        }
        poles.SetValue(index + 1, gp_Pnt{point.x, point.y, point.z});
        weights.SetValue(index + 1, weight);
    }
    const int degree = curve.Order() - 1;
    const auto bspline =
        curve.IsRational()
            ? make_handle<Geom_BSplineCurve>(poles, weights, knots->values, knots->multiplicities,
                                             degree)
            : make_handle<Geom_BSplineCurve>(poles, knots->values, knots->multiplicities, degree);
    BRepBuilderAPI_MakeEdge edge{bspline};
    if (!edge.IsDone()) {
        return {};
    }
    BRepBuilderAPI_MakeWire wire{edge.Edge()};
    if (!wire.IsDone()) {
        return {};
    }
    return wire.Wire();
}

}  // namespace lilivy::geometry::detail
