// SPDX-License-Identifier: GPL-3.0-or-later
#include "slices.hpp"

#include <BRepBuilderAPI_Copy.hxx>
#include <BRepLib.hxx>
#include <BRepTools.hxx>
#include <BRepTools_ReShape.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Geom2d_Curve.hxx>
#include <Geom_SphericalSurface.hxx>
#include <Geom_Surface.hxx>
#include <NCollection_Map.hxx>
#include <Precision.hxx>
#include <ShapeBuild_ReShape.hxx>
#include <ShapeUpgrade_FaceDivide.hxx>
#include <ShapeUpgrade_ShapeDivide.hxx>
#include <ShapeUpgrade_SplitSurface.hxx>
#include <ShapeUpgrade_SplitSurfaceAngle.hxx>
#include <ShapeUpgrade_WireDivide.hxx>
#include <Standard_Handle.hxx>
#include <Standard_Type.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Vec2d.hxx>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <numbers>
#include <numeric>
#include <utility>
#include <vector>

#include "make_handle.hpp"

namespace lilivy::geometry::detail {

namespace {

using ShapeMap = NCollection_Map<TopoDS_Shape, TopTools_ShapeMapHasher>;
using CurveHandle = opencascade::handle<Geom2d_Curve>;

/// The most a slice of a face on `surface` turns, in radians, the face
/// starting at `u` with its middle at `v`: `kWideSliceDegrees` if it turns
/// in a circle `wide` across or more, else `kSliceDegrees`. 0 for a face to
/// leave whole: one that turns about no axis, or a small ball's, whose
/// slices would meet at its poles.
double slice_angle(const opencascade::handle<Geom_Surface>& surface, double u, double v,
                   double wide) {
    constexpr double kHalfTurn = 180.0;
    if (!surface->IsUPeriodic()) {
        return 0.0;
    }
    const double across =
        surface->Value(u, v).Distance(surface->Value(u + (surface->UPeriod() / 2.0), v));
    if (across >= wide) {
        return kWideSliceDegrees * std::numbers::pi / kHalfTurn;
    }
    return surface->IsKind(STANDARD_TYPE(Geom_SphericalSurface))
               ? 0.0
               : kSliceDegrees * std::numbers::pi / kHalfTurn;
}

/// Whether `shape` has a face to cut into slices.
bool has_turning_face(const TopoDS_Shape& shape, double wide) {
    for (TopExp_Explorer each{shape, TopAbs_FACE}; each.More(); each.Next()) {
        const TopoDS_Face face = TopoDS::Face(each.Current());
        const opencascade::handle<Geom_Surface> surface = BRep_Tool::Surface(face);
        if (!surface->IsUPeriodic()) {
            continue;
        }
        double u_first = 0.0;
        double u_last = 0.0;
        double v_first = 0.0;
        double v_last = 0.0;
        BRepTools::UVBounds(face, u_first, u_last, v_first, v_last);
        const double angle = slice_angle(surface, u_first, (v_first + v_last) / 2.0, wide);
        if (angle > 0.0 && u_last - u_first > angle + Precision::Angular()) {
            return true;
        }
    }
    return false;
}

/// Cuts a surface as `ShapeUpgrade_SplitSurfaceAngle` does, at the angle
/// `slice_angle` gives for it.
class SplitTurns final : public ShapeUpgrade_SplitSurfaceAngle {
public:
    explicit SplitTurns(double wide) : ShapeUpgrade_SplitSurfaceAngle{0.0}, wide_{wide} {}

    void Compute(const bool segment) override {
        const double middle = (myVSplitValues->First() + myVSplitValues->Last()) / 2.0;
        const double angle = slice_angle(mySurface, myUSplitValues->First(), middle, wide_);
        if (angle > 0.0) {
            SetMaxAngle(angle);
            ShapeUpgrade_SplitSurfaceAngle::Compute(segment);
        }
    }

private:
    double wide_;
};

/// Brings the curves of each edge of `shape` to one range of parameters,
/// where the kernel left them at two: a slice's end may keep the range of
/// the surface on one side, and start from 0 on the other.
void match_ranges(const TopoDS_Shape& shape) {
    for (TopExp_Explorer each{shape, TopAbs_EDGE}; each.More(); each.Next()) {
        const TopoDS_Edge edge = TopoDS::Edge(each.Current());
        if (!BRep_Tool::Degenerated(edge) && !BRep_Tool::SameRange(edge)) {
            BRepLib::SameRange(edge, Precision::Confusion());
        }
    }
}

/// One use of an edge by a face turned forward: the edge as the face runs
/// along it, and its curve in the parameters of the whole face.
struct Use {
    TopoDS_Edge edge;
    CurveHandle curve;
    double first = 0.0;
    double last = 0.0;
};

/// A piece left of a slice: the face, the slice, and its edges' uses.
struct Piece {
    TopoDS_Face face;
    const Slice* slice = nullptr;
    std::vector<Use> uses;
};

/// How far to move `value` by whole periods to bring it within `first` to
/// `last`, give or take the kernel's tolerance: 0 if it is there, or the
/// surface has no `period`.
double period_shift(double value, double first, double last, double period) {
    const double slack = Precision::PConfusion() * 1e3;
    if (period > 0.0 && value < first - slack) {
        return std::ceil((first - slack - value) / period) * period;
    }
    if (period > 0.0 && value > last + slack) {
        return -std::ceil((value - last - slack) / period) * period;
    }
    return 0.0;
}

gp_Pnt2d middle_of(const Use& use) { return use.curve->Value(std::midpoint(use.first, use.last)); }

/// The whole turns that bring `point` of a surface's parameters into `into`.
gp_Vec2d turns_into(const gp_Pnt2d& point, const Rectangle& into) {
    return {period_shift(point.X(), into.u_first, into.u_last, into.u_period),
            period_shift(point.Y(), into.v_first, into.v_last, into.v_period)};
}

gp_Pnt2d middle_of(const Rectangle& rectangle) {
    return {std::midpoint(rectangle.u_first, rectangle.u_last),
            std::midpoint(rectangle.v_first, rectangle.v_last)};
}

/// The rectangle with no sides yet of the parameters of `surface`.
Rectangle parameters_of(const Geom_Surface& surface) {
    return {.u_period = surface.IsUPeriodic() ? surface.UPeriod() : 0.0,
            .v_period = surface.IsVPeriodic() ? surface.VPeriod() : 0.0};
}

/// Moves the curve of `use` by whole turns into the rectangle of `slice`: a
/// boolean may leave a hole's a turn away, which means the same on the
/// surface, but outside the whole face's border.
void bring_within(Use& use, const Rectangle& slice) {
    const gp_Vec2d turns = turns_into(middle_of(use), slice);
    if (turns.Magnitude() > 0.0) {
        use.curve = CurveHandle::DownCast(use.curve->Translated(turns));
    }
}

/// The surface `face` holds, wherever the face is placed. The kernel, asked
/// for the surface where it lies, copies a placed face's each time.
opencascade::handle<Geom_Surface> own_surface(const TopoDS_Face& face) {
    TopLoc_Location place;
    return BRep_Tool::Surface(face, place);
}

/// The pieces left in `shape` of `slices`.
std::vector<Piece> pieces_of(const TopoDS_Shape& shape, const std::vector<Slice>& slices) {
    std::vector<Piece> pieces;
    ShapeMap seen;
    for (TopExp_Explorer each{shape, TopAbs_FACE}; each.More(); each.Next()) {
        Piece piece{.face = TopoDS::Face(each.Current()), .slice = nullptr, .uses = {}};
        const auto slice = std::ranges::find(slices, own_surface(piece.face), &Slice::surface);
        if (slice == slices.end() || !seen.Add(piece.face)) {
            continue;
        }
        piece.slice = &*slice;
        const TopoDS_Face forward = TopoDS::Face(piece.face.Oriented(TopAbs_FORWARD));
        for (TopExp_Explorer wire{forward, TopAbs_WIRE}; wire.More(); wire.Next()) {
            for (TopExp_Explorer edge{wire.Current(), TopAbs_EDGE}; edge.More(); edge.Next()) {
                Use use;
                use.edge = TopoDS::Edge(edge.Current());
                use.curve = BRep_Tool::CurveOnSurface(use.edge, forward, use.first, use.last);
                if (!use.curve.IsNull()) {
                    bring_within(use, slice->within);
                }
                piece.uses.push_back(std::move(use));
            }
        }
        pieces.push_back(std::move(piece));
    }
    return pieces;
}

/// The other use in `uses` of the edge of `use`, by the piece beside it or
/// by its own across a seam; null if the edge has no other.
const Use* other_use(const std::vector<Use>& uses, const Use& use) {
    const auto found = std::ranges::find_if(uses, [&use](const Use& each) {
        return each.edge.IsSame(use.edge) && each.edge.Orientation() != use.edge.Orientation();
    });
    return found == uses.end() ? nullptr : &*found;
}

/// Whether `use` and `other`, the two uses of an edge, run along it at one
/// place of the parameters: it is where a slice ended. At two, it is the
/// seam where the surface closes, which the whole face has too.
bool between_slices(const Use& use, const Use* other) {
    constexpr double kApart = 1e-3;
    return other != nullptr && !use.curve.IsNull() && !other->curve.IsNull() &&
           middle_of(use).Distance(middle_of(*other)) < kApart;
}

/// Whether `first` and `second`, pieces of one face, meet where a slice
/// ended. Two that meet across the seam alone do not: the whole face ends
/// there too, and what is left of it on either side may be two faces.
bool meet(const Piece& first, const Piece& second) {
    return first.slice->whole.IsSame(second.slice->whole) &&
           first.face.Orientation() == second.face.Orientation() &&
           std::ranges::any_of(first.uses, [&second](const Use& use) {
               return between_slices(use, other_use(second.uses, use));
           });
}

/// `pieces` in groups, each the pieces of one face that hang together: what
/// a boolean parted for good (the metal between two seats) stays parted.
std::vector<std::vector<Piece>> groups_of(std::vector<Piece> pieces) {
    std::vector<std::vector<Piece>> groups;
    while (!pieces.empty()) {
        std::vector<Piece> group{std::move(pieces.back())};
        pieces.pop_back();
        for (std::size_t at = 0; at < group.size(); ++at) {
            const auto apart = std::ranges::partition(
                pieces, [&](const Piece& piece) { return !meet(group[at], piece); });
            std::vector<Piece> found{std::make_move_iterator(apart.begin()),
                                     std::make_move_iterator(apart.end())};
            pieces.erase(apart.begin(), apart.end());
            std::ranges::move(found, std::back_inserter(group));
        }
        groups.push_back(std::move(group));
    }
    return groups;
}

/// The edges `loose`, gathered into wires: each the edges that hang
/// together by their vertices.
std::vector<TopoDS_Wire> wires_of(std::vector<TopoDS_Edge> loose) {
    const BRep_Builder builder;
    std::vector<TopoDS_Wire> wires;
    while (!loose.empty()) {
        TopoDS_Wire wire;
        builder.MakeWire(wire);
        ShapeMap reached;
        const auto take = [&](const TopoDS_Edge& edge) {
            builder.Add(wire, edge);
            for (TopExp_Explorer vertex{edge, TopAbs_VERTEX}; vertex.More(); vertex.Next()) {
                reached.Add(vertex.Current());
            }
        };
        const auto meets = [&reached](const TopoDS_Edge& edge) {
            for (TopExp_Explorer vertex{edge, TopAbs_VERTEX}; vertex.More(); vertex.Next()) {
                if (reached.Contains(vertex.Current())) {
                    return true;
                }
            }
            return false;
        };
        take(loose.back());
        loose.pop_back();
        for (auto next = std::ranges::find_if(loose, meets); next != loose.end();
             next = std::ranges::find_if(loose, meets)) {
            take(*next);
            loose.erase(next);
        }
        wire.Closed(true);
        wires.push_back(std::move(wire));
    }
    return wires;
}

/// Gives the edge of `use` its curve on `face`: two if it is a seam, with
/// `other` its use on the other side.
void put_on(const TopoDS_Face& face, const Use& use, const Use* other) {
    const BRep_Builder builder;
    const TopoDS_Edge edge = TopoDS::Edge(use.edge.Oriented(TopAbs_FORWARD));
    const double tolerance = BRep_Tool::Tolerance(edge);
    if (other == nullptr) {
        builder.UpdateEdge(edge, use.curve, face, tolerance);
    } else if (use.edge.Orientation() == TopAbs_FORWARD) {
        builder.UpdateEdge(edge, use.curve, other->curve, face, tolerance);
    } else {
        builder.UpdateEdge(edge, other->curve, use.curve, face, tolerance);
    }
    builder.Range(edge, face, use.first, use.last);
}

/// The one face the pieces of `group` make once the edges between them are
/// gone. `uses` are those of every piece left of the same face, in other
/// groups too: an edge on the seam has a curve on either side of it, and
/// keeps both whichever face lies there.
TopoDS_Face joined_face(const std::vector<Piece>& group, const std::vector<Use>& uses) {
    const BRep_Builder builder;
    const TopoDS_Face& whole = group.front().slice->whole;
    TopLoc_Location place;
    const opencascade::handle<Geom_Surface> surface = BRep_Tool::Surface(whole, place);
    TopoDS_Face face;
    builder.MakeFace(face, surface, place, BRep_Tool::Tolerance(whole));
    std::vector<TopoDS_Edge> left;
    for (const Piece& piece : group) {
        for (const Use& use : piece.uses) {
            const Use* const other = other_use(uses, use);
            if (between_slices(use, other)) {
                continue;
            }
            if (!use.curve.IsNull()) {
                put_on(face, use, other);
            }
            left.push_back(use.edge);
        }
    }
    for (const TopoDS_Wire& wire : wires_of(std::move(left))) {
        builder.Add(face, wire);
    }
    return TopoDS::Face(face.Oriented(group.front().face.Orientation()));
}

/// The uses of the pieces in `groups` of the face `whole`.
std::vector<Use> uses_on(const std::vector<std::vector<Piece>>& groups, const TopoDS_Face& whole) {
    std::vector<Use> uses;
    for (const std::vector<Piece>& group : groups) {
        if (group.front().slice->whole.IsSame(whole)) {
            for (const Piece& piece : group) {
                std::ranges::copy(piece.uses, std::back_inserter(uses));
            }
        }
    }
    return uses;
}

/// A wire of a face, and the rectangle it takes of the parameters.
struct Border {
    TopoDS_Wire wire;
    Rectangle within;
};

double area_of(const Border& border) {
    const Rectangle& within = border.within;
    return (within.u_last - within.u_first) * (within.v_last - within.v_first);
}

/// The wires of `face`, whose surface has the periods of `parameters`.
std::vector<Border> borders_of(const TopoDS_Face& face, const Rectangle& parameters) {
    std::vector<Border> borders;
    for (TopExp_Explorer wire{face, TopAbs_WIRE}; wire.More(); wire.Next()) {
        Border border{.wire = TopoDS::Wire(wire.Current()), .within = parameters};
        Rectangle& within = border.within;
        BRepTools::UVBounds(face, border.wire, within.u_first, within.u_last, within.v_first,
                            within.v_last);
        borders.push_back(std::move(border));
    }
    return borders;
}

/// Moves the wire `hole` of `face` by whole turns into `outer`, its border.
void settle(const Border& hole, const Border& outer, const TopoDS_Face& face) {
    const gp_Vec2d turns = turns_into(middle_of(hole.within), outer.within);
    if (turns.Magnitude() == 0.0) {
        return;
    }
    for (TopExp_Explorer edge{hole.wire, TopAbs_EDGE}; edge.More(); edge.Next()) {
        Use use;
        use.edge = TopoDS::Edge(edge.Current());
        use.curve = BRep_Tool::CurveOnSurface(use.edge, face, use.first, use.last);
        if (!use.curve.IsNull()) {
            use.curve = CurveHandle::DownCast(use.curve->Translated(turns));
            put_on(face, use, nullptr);
        }
    }
}

/// The rectangle `surface`, a slice's own, takes of the parameters of
/// `whole`, the face it was cut from: moved by whole turns to where it lies
/// of the face's, which may start anywhere. The surface gives it from 0, and
/// the slices on either side of the seam would seem to meet there.
Rectangle rectangle_of(const Geom_Surface& surface, const Rectangle& whole) {
    Rectangle slice = whole;
    surface.Bounds(slice.u_first, slice.u_last, slice.v_first, slice.v_last);
    const gp_Vec2d turns = turns_into(middle_of(slice), whole);
    slice.u_first += turns.X();
    slice.u_last += turns.X();
    slice.v_first += turns.Y();
    slice.v_last += turns.Y();
    return slice;
}

/// The slices that `pieces`, cut from the face `whole`, are.
std::vector<Slice> slices_of(const TopoDS_Shape& pieces, const TopoDS_Face& whole) {
    Rectangle within = parameters_of(*BRep_Tool::Surface(whole));
    BRepTools::UVBounds(whole, within.u_first, within.u_last, within.v_first, within.v_last);
    std::vector<Slice> slices;
    for (TopExp_Explorer piece{pieces, TopAbs_FACE}; piece.More(); piece.Next()) {
        const opencascade::handle<Geom_Surface> surface =
            own_surface(TopoDS::Face(piece.Current()));
        slices.push_back(
            {.surface = surface, .within = rectangle_of(*surface, within), .whole = whole});
    }
    return slices;
}

}  // namespace

SlicedShape sliced(const TopoDS_Shape& shape, double wide) {
    if (!has_turning_face(shape, wide)) {
        return {.shape = shape, .slices = {}};
    }
    // Of a copy: cutting its faces may change the edges they are left with.
    BRepBuilderAPI_Copy copy{shape, true, false};
    const TopoDS_Shape& whole = copy.Shape();
    ShapeUpgrade_ShapeDivide divide{whole};
    const auto tool = make_handle<ShapeUpgrade_FaceDivide>();
    tool->SetSplitSurfaceTool(make_handle_as<ShapeUpgrade_SplitSurface, SplitTurns>(wide));
    tool->SetWireDivideTool({});  // The edges stay as they are.
    divide.SetSplitFaceTool(tool);
    // Each slice keeps the parameters of the whole surface, for `rejoined`.
    divide.SetSurfaceSegmentMode(false);
    divide.Perform();
    SlicedShape made{.shape = divide.Result(), .slices = {}};
    if (made.shape.IsNull()) {
        return {.shape = shape, .slices = {}};
    }
    match_ranges(made.shape);
    for (TopExp_Explorer face{whole, TopAbs_FACE}; face.More(); face.Next()) {
        const TopoDS_Shape pieces = divide.GetContext()->Apply(face.Current());
        // The face itself, or another the kernel made of it uncut.
        if (pieces.IsNull() || pieces.ShapeType() == TopAbs_FACE) {
            continue;
        }
        std::ranges::move(slices_of(pieces, TopoDS::Face(face.Current())),
                          std::back_inserter(made.slices));
    }
    return made;
}

TopoDS_Shape rejoined(const TopoDS_Shape& shape, const std::vector<Slice>& slices) {
    BRepTools_ReShape changes;
    const std::vector<std::vector<Piece>> groups = groups_of(pieces_of(shape, slices));
    for (const std::vector<Piece>& group : groups) {
        changes.Replace(group.front().face,
                        joined_face(group, uses_on(groups, group.front().slice->whole)));
        std::ranges::for_each(group.begin() + 1, group.end(),
                              [&changes](const Piece& piece) { changes.Remove(piece.face); });
    }
    return changes.Apply(shape);
}

void settle_holes(const TopoDS_Shape& shape) {
    for (TopExp_Explorer each{shape, TopAbs_FACE}; each.More(); each.Next()) {
        const TopoDS_Face face = TopoDS::Face(each.Current().Oriented(TopAbs_FORWARD));
        const Rectangle parameters = parameters_of(*BRep_Tool::Surface(face));
        if (parameters.u_period == 0.0 && parameters.v_period == 0.0) {
            continue;
        }
        const std::vector<Border> borders = borders_of(face, parameters);
        const auto outer = std::ranges::max_element(borders, {}, area_of);
        for (const Border& hole : borders) {
            if (!hole.wire.IsSame(outer->wire)) {
                settle(hole, *outer, face);
            }
        }
    }
}

}  // namespace lilivy::geometry::detail
