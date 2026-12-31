// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/thin_metal.hpp"

#include <BRepBndLib.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <Geom_Surface.hxx>
#include <IntCurvesFace_Intersector.hxx>
#include <Precision.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopAbs_State.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Ax2.hxx>
#include <gp_Dir.hxx>
#include <gp_Lin.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <deque>
#include <expected>
#include <iterator>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "face_normal.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/cutter.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"
#include "topology.hpp"

namespace lilivy::geometry {

namespace {

/// How many ways a seat is looked at round its axis from each point of it:
/// one every 5°.
constexpr int kRound = 72;

/// The cosine of how far, at most, two walls may turn from facing each other
/// (30°) and have thin metal between them: past that it is an edge.
constexpr double kFacing = std::numbers::sqrt3 / 2.0;

/// Further than any line inside a solid runs.
constexpr double kFar = 4.0 * kModelingExtent.value();

/// Where a line meets the skin of a solid: how far along the line, and
/// which way is out of the solid there.
struct Hit {
    double at;
    gp_Dir out;
};

Bnd_Box box_of(const TopoDS_Shape& shape, double grown) {
    Bnd_Box box;
    BRepBndLib::Add(shape, box, false);
    box.Enlarge(grown);
    return box;
}

/// A face, and the box round it.
struct BoxedFace {
    TopoDS_Face face;
    Bnd_Box box;
};

std::vector<BoxedFace> boxed_faces(const TopoDS_Shape& solid) {
    std::vector<BoxedFace> faces;
    for (TopExp_Explorer face{solid, TopAbs_FACE}; face.More(); face.Next()) {
        faces.push_back({.face = TopoDS::Face(face.Current()), .box = box_of(face.Current(), 0.0)});
    }
    return faces;
}

/// The faces of a solid, for lines to be sent at.
class Skin final {
public:
    /// Those of `faces` that `near` reaches.
    Skin(const std::vector<BoxedFace>& faces, const Bnd_Box& near) {
        for (const auto& [face, box] : faces) {
            if (!near.IsOut(box)) {
                faces_.emplace_back(face, Precision::Confusion());
                boxes_.push_back(box);
            }
        }
    }
    /// The cutter of `seat`.
    explicit Skin(const Seat& seat)
        : Skin{boxed_faces(detail::ShapeAccess::occt(seat.cutter)),
               box_of(detail::ShapeAccess::occt(seat.cutter), 0.0)} {}

    /// The first place, from `from` to `to` along it, where the line from
    /// `start` along `way` meets the skin; none if it does not.
    [[nodiscard]] std::optional<Hit> first(const gp_Pnt& start, const gp_Dir& way, double from,
                                           double to) {
        const gp_Lin line{start, way};
        Bnd_Box reach;
        reach.Add(start.Translated(gp_Vec{way} * from));
        reach.Add(start.Translated(gp_Vec{way} * to));
        const IntCurvesFace_Intersector* nearest = nullptr;
        double at = to;
        double u = 0.0;
        double v = 0.0;
        // A face at a time, and not the kernel's own search of a whole shape:
        // reading what that found copies its handles, which sends the static
        // analyzer's count of them astray (a false NewDelete report).
        for (auto [face, box] : std::views::zip(faces_, boxes_)) {
            if (reach.IsOut(box)) {
                continue;
            }
            face.Perform(line, from, at);
            if (!face.IsDone()) {
                failed_ = true;
                continue;
            }
            for (int index = 1; index <= face.NbPnt(); ++index) {
                if (face.WParameter(index) < at) {
                    at = face.WParameter(index);
                    u = face.UParameter(index);
                    v = face.VParameter(index);
                    nearest = &face;
                }
            }
        }
        if (nearest == nullptr) {
            return std::nullopt;
        }
        TopLoc_Location place;
        // Lent by the face, never copied (surface.cpp says why).
        const Geom_Surface& surface = *BRep_Tool::Surface(nearest->Face(), place);
        // None at a cone's tip, or a ball's pole.
        return detail::face_normal(nearest->Face(), surface, place.Transformation(), u, v)
            .transform([at](const gp_Dir& out) { return Hit{.at = at, .out = out}; });
    }

    /// Whether the kernel could not follow a line.
    [[nodiscard]] bool failed() const noexcept { return failed_; }

private:
    // Made in place, and never moved: the kernel gives them no move.
    std::deque<IntCurvesFace_Intersector> faces_;
    std::vector<Bnd_Box> boxes_;  // Round each of them, in their order.
    bool failed_ = false;
};

/// Whether a line along `way` leaves the solid at `hit`, and does not enter.
bool leaves(const Hit& hit, const gp_Dir& way) { return hit.out.Dot(way) > 0.0; }

/// Thin metal behind the wall of a seat: from where on the wall and which
/// way square to it, how thick, which way what ends it looks, and whether that
/// is another seat's wall and not the metal's own skin.
struct Thin {
    gp_Pnt start;
    gp_Dir behind;
    double thickness;
    gp_Dir end;
    bool to_seat;
};

gp_Pnt point(const core::Point3& at) { return {at.x, at.y, at.z}; }

/// The measure `thinnest_metal` makes, one seat at a time.
class Measure final {
public:
    Measure(const Shape& metal, std::span<const Seat> seats, core::Millimetres least)
        : box_{box_of(detail::ShapeAccess::occt(metal), 0.0)},
          faces_{boxed_faces(detail::ShapeAccess::occt(metal))},
          seats_{seats},
          least_{least.value()},
          cutters_(seats.begin(), seats.end()) {
        for (TopExp_Explorer solid{detail::ShapeAccess::occt(metal), TopAbs_SOLID}; solid.More();
             solid.Next()) {
            solids_.emplace_back(solid.Current());
        }
        std::ranges::transform(seats, std::back_inserter(boxes_), [this](const Seat& seat) {
            return box_of(detail::ShapeAccess::occt(seat.cutter), least_);
        });
    }

    /// Looks at the metal round seat `at`, from points down its axis.
    std::expected<void, GeometryError> look_round(std::size_t at, const Interrupt& interrupt) {
        const std::vector<core::Point3>& hollow = seats_[at].hollow;
        if (hollow.size() < 2) {
            return {};  // No axis to look from.
        }
        Around around{.seat = at,
                      .up = gp_Dir{gp_Vec{point(hollow.front()), point(hollow.back())}},
                      .skin = Skin{faces_, boxes_[at]},
                      .near = {}};
        for (std::size_t other = 0; other < cutters_.size(); ++other) {
            if (other != at && !boxes_[at].IsOut(boxes_[other])) {
                around.near.push_back(other);
            }
        }
        const std::vector<gp_Dir> round = level(around.up);
        // From the bottom up, the reach of the seat each way at the level
        // below: where it widens at once, there is a ledge between the two.
        std::vector<double> below(round.size(), 0.0);
        gp_Pnt last;
        for (const gp_Pnt& from : stations(at, around.up)) {
            if (interrupt.stopped()) {
                return detail::fail(GeometryErrorKind::Cancelled,
                                    core::marked("Message", "measuring the metal was cancelled"));
            }
            const double rise = below.front() > 0.0 ? last.Distance(from) : 0.0;
            for (std::size_t way = 0; way < round.size(); ++way) {
                const double reach = look(around, from, round[way], true);
                look_down(around, from, round[way], below[way], reach, rise);
                below[way] = reach;
            }
            last = from;
        }
        failed_ = failed_ || around.skin.failed();
        return {};
    }

    /// The thinnest metal seen; a `KernelFailure` if none was and the kernel
    /// could not look everywhere.
    [[nodiscard]] std::expected<std::optional<ThinMetal>, GeometryError> thinnest() const {
        if (!thinnest_ && (failed_ || std::ranges::any_of(cutters_, &Skin::failed))) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the metal could not be measured"));
        }
        return thinnest_;
    }

private:
    /// A seat and what is near it: the faces of the metal and the other seats
    /// its cutter comes within the distance looked for of, by their boxes.
    struct Around {
        std::size_t seat;
        gp_Dir up;
        Skin skin;
        std::vector<std::size_t> near;
    };

    /// The points of the axis of seat `at` to look from, the lowest first:
    /// just above the bottom, halfway to the lowest point of its hollow, and
    /// each of those and halfway to the next.
    [[nodiscard]] std::vector<gp_Pnt> stations(std::size_t at, const gp_Dir& up) {
        constexpr double kHalf = 0.5;
        constexpr std::array kDown{0.98, kHalf};
        const std::vector<core::Point3>& hollow = seats_[at].hollow;
        const gp_Pnt low = point(hollow.front());
        std::vector<gp_Pnt> from;
        if (const auto bottom = cutters_[at].first(low, up.Reversed(), 0.0, kFar)) {
            std::ranges::transform(kDown, std::back_inserter(from), [&](double part) {
                return low.Translated(gp_Vec{up} * (-part * bottom->at));
            });
        }
        for (std::size_t step = 0; step + 1 < hollow.size(); ++step) {
            const gp_Vec to_next{point(hollow[step]), point(hollow[step + 1])};
            from.push_back(point(hollow[step]));
            from.push_back(from.back().Translated(to_next * kHalf));
        }
        return from;
    }

    /// The ways round `up`, square to it.
    [[nodiscard]] static std::vector<gp_Dir> level(const gp_Dir& up) {
        const gp_Ax2 frame{gp_Pnt{}, up};
        std::vector<gp_Dir> ways;
        ways.reserve(kRound);
        for (int step = 0; step < kRound; ++step) {
            const double turn = 2.0 * std::numbers::pi * step / kRound;
            ways.emplace_back(gp_Vec{frame.XDirection()} * std::cos(turn) +
                              gp_Vec{frame.YDirection()} * std::sin(turn));
        }
        return ways;
    }

    /// Looks down from the level of `from`, along `way` from the axis, at a
    /// ledge the seat has between there and the level `rise` below, where it
    /// reaches `below` and not `reach`: the floor of the hole, and that of a
    /// cabochon's seat round its hole. A slope is seen level.
    void look_down(Around& around, const gp_Pnt& from, const gp_Dir& way, double below,
                   double reach, double rise) {
        constexpr double kFlat = 4.0;  // Within 14° of level.
        constexpr std::array kAcross{0.03, 0.5, 0.97};
        if (reach - below <= kFlat * rise) {
            return;
        }
        for (const double part : kAcross) {
            const double out = std::lerp(below, reach, part);
            look(around, from.Translated(gp_Vec{way} * out), around.up.Reversed(), false);
        }
    }

    /// Looks from `from`, inside a seat, along `way`, and keeps what metal is
    /// behind the wall there if it is the thinnest yet, a wall and not an
    /// edge. Gives how far the wall is: 0 if there is none.
    double look(Around& around, const gp_Pnt& from, const gp_Dir& way, bool level) {
        const auto wall = cutters_[around.seat].first(from, way, 0.0, kFar);
        if (!wall) {
            return 0.0;
        }
        const auto thin = behind(around, from.Translated(gp_Vec{way} * wall->at), wall->out);
        const double bound = thinnest_ ? thinnest_->thickness.value() : least_;
        if (thin && thin->thickness < bound && thin->end.Dot(thin->behind) > kFacing &&
            !runs_out(around, *thin, level)) {
            thinnest_ = ThinMetal{
                .where = thin->to_seat ? ThinMetal::Where::BetweenSeats : ThinMetal::Where::AtASide,
                .thickness = core::Millimetres{thin->thickness}};
        }
        return wall->at;
    }

    /// The metal behind `start`, on the wall of a seat, along `way`, square to
    /// it: none if it is as thick as `least_`, or there is none.
    [[nodiscard]] std::optional<Thin> behind(Around& around, const gp_Pnt& start,
                                             const gp_Dir& way) {
        const auto end = around.skin.first(start, way, -Precision::Confusion(), least_);
        if (end && !leaves(*end, way)) {
            return std::nullopt;  // Air, and metal past it.
        }
        std::optional<Thin> thin;
        if (end) {
            thin = Thin{.start = start,
                        .behind = way,
                        .thickness = end->at,
                        .end = end->out,
                        .to_seat = false};
        }
        for (const std::size_t other : around.near) {
            const double to = thin ? thin->thickness : least_;
            const auto wall = cutters_[other].first(start, way, -Precision::Confusion(), to);
            if (wall && leaves(*wall, way)) {
                return std::nullopt;  // Inside the other seat.
            }
            if (wall) {
                thin = Thin{.start = start,
                            .behind = way,
                            .thickness = wall->at,
                            .end = wall->out.Reversed(),
                            .to_seat = true};
            }
        }
        if (thin && (thin->thickness <= Precision::Confusion() ||
                     (thin->to_seat && !end && !in_metal(start)))) {
            return std::nullopt;
        }
        return thin;
    }

    /// Whether `thin` is the edge of something and not a wall: whether its two
    /// sides meet a little further along, where the seat opens the metal's
    /// skin or runs into another seat. Followed down the way it thins, by the
    /// planes of its sides there, as Newton's method finds a root.
    ///
    /// Between two seats it is followed `level` only: seats that lean together
    /// may meet below, and what stands between them above is a fin all the
    /// same. On a floor, not `level`, it is followed round the rim from there.
    [[nodiscard]] bool runs_out(Around& around, Thin thin, bool level) {
        constexpr int kSteps = 12;
        const double nothing = least_ / 100.0;
        bool at_rim = false;
        for (int step = 0; step < kSteps; ++step) {
            gp_Vec along = across(thin);
            if (level && thin.to_seat) {
                along = without(along, gp_Vec{around.up});
            }
            const gp_Vec out = from_axis(around, thin.start);
            if (at_rim) {
                along = without(along, out);
            }
            const std::optional<gp_Vec> to_end = to_where_it_ends(thin, along);
            if (!to_end) {
                return false;
            }
            gp_Pnt next = thin.start.Translated(*to_end);
            if (at_rim) {
                // As far from the axis as before: the rim curves away from its
                // tangent.
                const double beyond =
                    off_axis(around, next).Magnitude() - off_axis(around, thin.start).Magnitude();
                next.Translate(from_axis(around, next) * -beyond);
            }
            const auto wall = wall_at(around, next, thin.behind);
            if (!wall && (level || at_rim)) {
                return false;  // The seat's wall ends before.
            }
            if (!wall) {
                at_rim = true;
                continue;
            }
            const auto further = behind(around, wall->first, wall->second);
            if (!further) {
                const gp_Pnt past = wall->first.Translated(gp_Vec{wall->second} * nothing);
                return !in_metal(past) || in_another(around, past);
            }
            if (further->thickness < nothing) {
                return true;
            }
            if (further->thickness >= thin.thickness) {
                return false;
            }
            thin = *further;
        }
        return true;
    }

    /// How much, and which way along its wall, what ends `thin` leans in.
    [[nodiscard]] static gp_Vec across(const Thin& thin) {
        const double facing = thin.end.Dot(thin.behind);
        return (gp_Vec{thin.end} - gp_Vec{thin.behind} * facing) / facing;
    }

    /// `vector` without its part along `unit`.
    [[nodiscard]] static gp_Vec without(const gp_Vec& vector, const gp_Vec& unit) {
        return vector - unit * vector.Dot(unit);
    }

    /// The way from where `thin` starts to where its sides would meet, thinning
    /// as `along` says; none if they do not, or too far away for an edge: metal
    /// that long and thin is a wall.
    [[nodiscard]] static std::optional<gp_Vec> to_where_it_ends(const Thin& thin,
                                                                const gp_Vec& along) {
        constexpr double kLongest = 0.3;  // In millimetres.
        const double thins = along.Magnitude();
        if (thin.thickness > thins * kLongest) {
            return std::nullopt;
        }
        return along * (thin.thickness / (thins * thins));
    }

    /// The way out from the axis of the seat to `at`, square to it: a unit
    /// long, and as long as it is.
    [[nodiscard]] gp_Vec from_axis(const Around& around, const gp_Pnt& at) const {
        const gp_Vec out = off_axis(around, at);
        return out.Magnitude() > Precision::Confusion() ? out.Normalized() : gp_Vec{};
    }
    [[nodiscard]] gp_Vec off_axis(const Around& around, const gp_Pnt& at) const {
        return without(gp_Vec{point(seats_[around.seat].hollow.front()), at}, gp_Vec{around.up});
    }

    /// The place on the wall of the seat by `at`, and which way is out of the
    /// seat there, looking along `way`; none if it has no wall there.
    [[nodiscard]] std::optional<std::pair<gp_Pnt, gp_Dir>> wall_at(const Around& around,
                                                                   const gp_Pnt& at,
                                                                   const gp_Dir& way) {
        constexpr double kInside = 0.02;  // How far in front of the wall to look from.
        const gp_Pnt from = at.Translated(gp_Vec{way} * -kInside);
        const auto wall = cutters_[around.seat].first(from, way, 0.0, 2.0 * kInside);
        if (!wall || !leaves(*wall, way)) {
            return std::nullopt;
        }
        return std::pair{from.Translated(gp_Vec{way} * wall->at), wall->out};
    }

    /// Whether `at` is inside the metal, before it was cut.
    [[nodiscard]] bool in_metal(const gp_Pnt& at) {
        return !box_.IsOut(at) &&
               std::ranges::any_of(solids_, [&at](BRepClass3d_SolidClassifier& solid) {
                   solid.Perform(at, Precision::Confusion());
                   return solid.State() == TopAbs_IN;
               });
    }

    /// Whether `at` is inside the cutter of another seat near.
    [[nodiscard]] bool in_another(const Around& around, const gp_Pnt& at) {
        return std::ranges::any_of(around.near, [&](std::size_t other) {
            const auto wall = cutters_[other].first(at, around.up, 0.0, kFar);
            return wall && leaves(*wall, around.up);
        });
    }

    Bnd_Box box_;                                     // Round the metal.
    std::vector<BoxedFace> faces_;                    // The metal's.
    std::deque<BRepClass3d_SolidClassifier> solids_;  // Loaded once: many points are asked for.
    std::span<const Seat> seats_;
    double least_;
    std::deque<Skin> cutters_;  // Made in place, as a skin's faces are.
    std::vector<Bnd_Box> boxes_;
    std::optional<ThinMetal> thinnest_;
    bool failed_ = false;
};

}  // namespace

std::expected<std::optional<ThinMetal>, GeometryError> thinnest_metal(
    const Shape& metal, std::span<const Seat> seats, core::Millimetres least,
    const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<std::optional<ThinMetal>, GeometryError> {
        if (!detail::is_solids(detail::ShapeAccess::occt(metal))) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "input %1 must be a solid"), 1);
        }
        Measure measure{metal, seats, least};
        for (std::size_t at = 0; at < seats.size(); ++at) {
            if (const auto looked = measure.look_round(at, interrupt); !looked) {
                return std::unexpected{looked.error()};
            }
        }
        return measure.thinnest();
    });
}

}  // namespace lilivy::geometry
