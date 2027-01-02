// SPDX-License-Identifier: GPL-3.0-or-later
// Periodic splines cut open where a shape's faces and edges start on them,
// for the `.3dm` writer: a source of its own (rhino_out_parts.hpp says why).
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepTools.hxx>
#include <BRepTools_CopyModification.hxx>
#include <BRepTools_Modifier.hxx>
#include <BRep_Tool.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_Curve.hxx>
#include <Geom_RectangularTrimmedSurface.hxx>
#include <Geom_Surface.hxx>
#include <Geom_SurfaceOfLinearExtrusion.hxx>
#include <Geom_SurfaceOfRevolution.hxx>
#include <NCollection_Array1.hxx>
#include <Precision.hxx>
#include <Standard_Handle.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <algorithm>
#include <cmath>

#include "make_handle.hpp"
#include "rhino_out_parts.hpp"

namespace lilivy::geometry::detail {

namespace {

/// The values of a parameter that a face or an edge uses.
struct Used {
    double first;
    double last;
};

/// Whether `used` lies in the one span of a periodic spline that its knots
/// name, from `first` to `last`.
bool in_span(const Used& used, double first, double last) {
    return used.first >= first - Precision::PConfusion() &&
           used.last <= last + Precision::PConfusion();
}

/// Where a span of `period` that holds `used` starts. The bounds of a face
/// that goes all the way round can come out a rounding longer than the
/// period: what is over is then left out evenly.
double start_of(const Used& used, double period) {
    constexpr double kHalf = 0.5;
    const double over = used.last - used.first - period;
    return over > 0.0 ? used.first + (over * kHalf) : used.first;
}

/// Cuts `curve`, a copy of its own, open so that it runs once over `used`,
/// with no period. Nothing, and false, for a curve that needs none of it.
bool open_curve(Geom_BSplineCurve& curve, const Used& used) {
    if (!curve.IsPeriodic() || in_span(used, curve.FirstParameter(), curve.LastParameter())) {
        return false;
    }
    curve.SetOrigin(start_of(used, curve.Period()), Precision::PConfusion());
    curve.SetNotPeriodic();
    return true;
}

/// One of a spline surface's two directions, as `open_direction` needs it.
struct Along {
    bool (Geom_BSplineSurface::*is_periodic)() const;
    const NCollection_Array1<double>& (Geom_BSplineSurface::*knots)() const;
    void (Geom_BSplineSurface::*set_knots)(const NCollection_Array1<double>&);
    void (Geom_BSplineSurface::*insert)(double, int, double, bool);
    void (Geom_BSplineSurface::*set_origin)(int);
    void (Geom_BSplineSurface::*set_not_periodic)();
};

/// As `open_curve`, for one direction of `surface`.
bool open_direction(Geom_BSplineSurface& surface, const Along& along, const Used& used) {
    if (!(surface.*along.is_periodic)()) {
        return false;
    }
    const double first = (surface.*along.knots)().First();
    const double last = (surface.*along.knots)().Last();
    if (in_span(used, first, last)) {
        return false;
    }
    const double period = last - first;
    const double start = start_of(used, period);
    // The start, moved into the span the knots name, must be a knot there.
    const double turns = std::floor((start - first + Precision::PConfusion()) / period);
    const double within = std::clamp(start - (turns * period), first, last);
    (surface.*along.insert)(within, 1, Precision::PConfusion(), false);
    const NCollection_Array1<double>& knots = (surface.*along.knots)();
    int nearest = knots.Lower();
    for (int index = knots.Lower() + 1; index <= knots.Upper(); ++index) {
        if (std::abs(knots(index) - within) < std::abs(knots(nearest) - within)) {
            nearest = index;
        }
    }
    (surface.*along.set_origin)(nearest);
    (surface.*along.set_not_periodic)();
    // Back to where the face is: its parameter curves stay as they are.
    NCollection_Array1<double> moved{(surface.*along.knots)()};
    std::ranges::transform(moved, moved.begin(),
                           [move = turns * period](double knot) { return knot + move; });
    (surface.*along.set_knots)(moved);
    return true;
}

/// The directions of a surface that were cut open.
struct Opened {
    bool u = false;
    bool v = false;
};

/// Cuts `surface`, a copy of a face's own, open so that it runs once over
/// `along_u` and `along_v`, its parameters as they were.
Opened open_surface(const opencascade::handle<Geom_Surface>& surface, const Used& along_u,
                    const Used& along_v) {
    if (const auto spline = opencascade::handle<Geom_BSplineSurface>::DownCast(surface);
        !spline.IsNull()) {
        return {.u = open_direction(*spline,
                                    {.is_periodic = &Geom_BSplineSurface::IsUPeriodic,
                                     .knots = &Geom_BSplineSurface::UKnots,
                                     .set_knots = &Geom_BSplineSurface::SetUKnots,
                                     .insert = &Geom_BSplineSurface::InsertUKnot,
                                     .set_origin = &Geom_BSplineSurface::SetUOrigin,
                                     .set_not_periodic = &Geom_BSplineSurface::SetUNotPeriodic},
                                    along_u),
                .v = open_direction(*spline,
                                    {.is_periodic = &Geom_BSplineSurface::IsVPeriodic,
                                     .knots = &Geom_BSplineSurface::VKnots,
                                     .set_knots = &Geom_BSplineSurface::SetVKnots,
                                     .insert = &Geom_BSplineSurface::InsertVKnot,
                                     .set_origin = &Geom_BSplineSurface::SetVOrigin,
                                     .set_not_periodic = &Geom_BSplineSurface::SetVNotPeriodic},
                                    along_v)};
    }
    // A swept surface is periodic where its profile is.
    if (const auto extruded = opencascade::handle<Geom_SurfaceOfLinearExtrusion>::DownCast(surface);
        !extruded.IsNull()) {
        const auto profile =
            opencascade::handle<Geom_BSplineCurve>::DownCast(extruded->BasisCurve());
        if (!profile.IsNull() && open_curve(*profile, along_u)) {
            extruded->SetBasisCurve(profile);
            return {.u = true, .v = false};
        }
    }
    if (const auto revolved = opencascade::handle<Geom_SurfaceOfRevolution>::DownCast(surface);
        !revolved.IsNull()) {
        const auto profile =
            opencascade::handle<Geom_BSplineCurve>::DownCast(revolved->BasisCurve());
        if (!profile.IsNull() && open_curve(*profile, along_v)) {
            revolved->SetBasisCurve(profile);
            return {.u = false, .v = true};
        }
    }
    return {};
}

/// As `open_surface`, for a surface that may be a part of another.
Opened open_part(const opencascade::handle<Geom_Surface>& surface, const Used& along_u,
                 const Used& along_v) {
    const auto part = opencascade::handle<Geom_RectangularTrimmedSurface>::DownCast(surface);
    if (part.IsNull()) {
        return open_surface(surface, along_u, along_v);
    }
    const opencascade::handle<Geom_Surface>& whole = part->BasisSurface();
    const Opened opened = open_surface(whole, along_u, along_v);
    if (opened.u || opened.v) {
        // The part was named in the period that is gone: as far as the surface
        // now goes, which the face's own boundary trims.
        Used u{};
        Used v{};
        Used whole_u{};
        Used whole_v{};
        part->Bounds(u.first, u.last, v.first, v.last);
        whole->Bounds(whole_u.first, whole_u.last, whole_v.first, whole_v.last);
        u = opened.u ? whole_u : u;
        v = opened.v ? whole_v : v;
        part->SetTrim(u.first, u.last, v.first, v.last);
    }
    return opened;
}

/// Whether `used` goes all the way round a surface that closes, cut open to
/// run from `first` to `last`.
bool goes_round(const Used& used, double first, double last) {
    return used.last - used.first >= last - first - Precision::PConfusion();
}

/// Whether a face over `along_u` and `along_v` of `surface`, which was cut
/// open, goes all the way round it. Of a part of a surface it is the whole
/// that says: cut open, the part goes as far.
bool meets_itself(const opencascade::handle<Geom_Surface>& surface, const Used& along_u,
                  const Used& along_v) {
    const auto part = opencascade::handle<Geom_RectangularTrimmedSurface>::DownCast(surface);
    const Geom_Surface& whole = part.IsNull() ? *surface : *part->BasisSurface();
    Used u{};
    Used v{};
    whole.Bounds(u.first, u.last, v.first, v.last);
    return (whole.IsUClosed() && goes_round(along_u, u.first, u.last)) ||
           (whole.IsVClosed() && goes_round(along_v, v.first, v.last));
}

/// Gives each face, and each edge, on a periodic spline outside the span
/// its knots name a copy of it cut open where the face or edge starts.
class OpenSplines final : public BRepTools_CopyModification {
public:
    OpenSplines() : BRepTools_CopyModification{true, false} {}

    bool NewSurface(const TopoDS_Face& face, opencascade::handle<Geom_Surface>& surface,
                    TopLoc_Location& location, double& tolerance, bool& turn_wires,
                    bool& turn_face) override {
        // A copy, which is changed in place.
        if (!BRepTools_CopyModification::NewSurface(face, surface, location, tolerance, turn_wires,
                                                    turn_face) ||
            surface.IsNull()) {
            return false;
        }
        Used along_u{};
        Used along_v{};
        BRepTools::UVBounds(face, along_u.first, along_u.last, along_v.first, along_v.last);
        const Opened opened = open_part(surface, along_u, along_v);
        if (!opened.u && !opened.v) {
            return false;
        }
        closes_ = closes_ || meets_itself(surface, along_u, along_v);
        return true;
    }

    bool NewCurve(const TopoDS_Edge& edge, opencascade::handle<Geom_Curve>& curve,
                  TopLoc_Location& location, double& tolerance) override {
        Used along{};
        BRep_Tool::Range(edge, along.first, along.last);
        if (!BRepTools_CopyModification::NewCurve(edge, curve, location, tolerance)) {
            return false;
        }
        const auto spline = opencascade::handle<Geom_BSplineCurve>::DownCast(curve);
        return !spline.IsNull() && open_curve(*spline, along);
    }

    /// Whether a face was met that goes all the way round a surface cut open:
    /// it may have two edges where it was cut, for the one seam.
    [[nodiscard]] bool closes() const { return closes_; }

private:
    bool closes_ = false;
};

}  // namespace

TopoDS_Shape with_open_splines(const TopoDS_Shape& shape) {
    const auto modification = make_handle<OpenSplines>();
    const BRepTools_Modifier modifier{shape, modification};
    const TopoDS_Shape& opened = modifier.ModifiedShape(shape);
    if (!modification->closes()) {
        return opened;
    }
    BRepBuilderAPI_Sewing sewing{Precision::Confusion()};
    sewing.Add(opened);
    sewing.Perform();
    const TopoDS_Shape sewn = sewing.SewedShape();
    return sewn.IsNull() ? opened : sewn;
}

}  // namespace lilivy::geometry::detail
