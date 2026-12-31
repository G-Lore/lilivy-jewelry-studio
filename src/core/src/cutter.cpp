// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/cutter.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

namespace {

constexpr double kHalfTurnDegrees = 180.0;

double radians(Degrees angle) noexcept {
    return angle.value() * std::numbers::pi / kHalfTurnDegrees;
}

/// The pavilion's angle of `gem`, in radians: its slope from the girdle's
/// plane.
double pavilion_angle(const Gem& gem) noexcept {
    return radians(gem.proportions().values().pavilion_angle);
}

double dot(const Vector3& lhs, const Vector3& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

Vector3 cross(const Vector3& lhs, const Vector3& rhs) noexcept {
    return {.x = (lhs.y * rhs.z) - (lhs.z * rhs.y),
            .y = (lhs.z * rhs.x) - (lhs.x * rhs.z),
            .z = (lhs.x * rhs.y) - (lhs.y * rhs.x)};
}

/// How far `point` is from the ray from the origin along `along`.
double ray_distance(const Vector3& point, const Vector3& along) noexcept {
    const double share = std::max(0.0, dot(point, along) / dot(along, along));
    return std::hypot(point.x - (share * along.x), point.y - (share * along.y),
                      point.z - (share * along.z));
}

/// How far `point` is from the flat wedge between the rays from the origin
/// along `from` and along `to`: from the plane they span where `point`'s
/// foot on it is between them, else from the nearer ray.
double wedge_distance(const Vector3& point, const Vector3& from, const Vector3& to) noexcept {
    const Vector3 normal = cross(from, to);
    const double area = dot(normal, normal);
    if (area > 0.0) {
        const double off = dot(point, normal) / area;
        const Vector3 foot{.x = point.x - (off * normal.x),
                           .y = point.y - (off * normal.y),
                           .z = point.z - (off * normal.z)};
        // The foot as a share of each ray, by the Gram matrix of the two.
        const double from_from = dot(from, from);
        const double from_to = dot(from, to);
        const double to_to = dot(to, to);
        const double along_from = dot(foot, from);
        const double along_to = dot(foot, to);
        const double determinant = (from_from * to_to) - (from_to * from_to);
        const double of_from = ((along_from * to_to) - (along_to * from_to)) / determinant;
        const double of_to = ((along_to * from_from) - (along_from * from_to)) / determinant;
        if (of_from >= 0.0 && of_to >= 0.0) {
            return std::abs(off) * std::sqrt(area);
        }
    }
    return std::min(ray_distance(point, from), ray_distance(point, to));
}

bool within(double value, double least, double most) noexcept {
    return value >= least && value <= most;
}

/// The standard spec's numbers (`CutterSpec::standard`).
constexpr CutterValues kStandard{.girdle_clearance = Millimetres{0.05},
                                 .seat_height = Millimetres{0.3},
                                 .top_extension = Millimetres{2.0},
                                 .pavilion_clearance = Millimetres{0.05},
                                 .hole_diameter = 0.5,
                                 .hole_depth = Millimetres{1.0}};

/// Enough halvings to find how far a wall may close in on a corner to far
/// below `kCoincidence`, on a stone of 30 mm.
constexpr int kHalvings = 60;

/// How many stretches each edge of a stone's facets is cut into, for the
/// points along it the slope is made to hold.
constexpr int kEdgeSamples = 24;

/// How many times a slope carried on up may double how far it widens, to
/// hold a point with its clearance: far more than any clearance the
/// ranges allow needs.
constexpr int kDoublings = 32;

/// How much a slope carried on up widens from one try to the next.
constexpr double kWidening = 2.0;

/// The least lag a slope is given, if it has one: a straight wall under
/// the girdle any shorter would be a sliver of a face no kernel makes.
constexpr double kLeastLag = 1e-4;

/// The shortest side a cutter's wall is given, for the same reason.
constexpr double kLeastSide = 1e-4;

/// The corners of `gem`'s facets in its own frame: x along its length, z
/// out of its table, the origin the girdle's centre.
std::vector<Point3> local_corners(const Gem& gem) {
    const Frame& frame = gem.frame();
    const auto local = [&frame](const Point3& point) {
        const Vector3 from{.x = point.x - frame.origin().x,
                           .y = point.y - frame.origin().y,
                           .z = point.z - frame.origin().z};
        const auto along = [&from](const Vector3& axis) {
            return (from.x * axis.x) + (from.y * axis.y) + (from.z * axis.z);
        };
        return Point3{.x = along(frame.x()), .y = along(frame.y()), .z = along(frame.z())};
    };
    std::vector<Point3> corners;
    const Polyhedron polyhedron = facets(gem);
    corners.reserve(polyhedron.positions.size());
    std::ranges::transform(polyhedron.positions, std::back_inserter(corners), local);
    return corners;
}

/// Points along every edge of `gem`'s facets, `kEdgeSamples` + 1 to an edge
/// counting both its corners, in its own frame. A slope over an outline
/// that is not convex (the heart's) is not convex either, so holding two
/// corners does not hold the edge between them.
std::vector<Point3> local_edge_points(const Gem& gem) {
    const std::vector<Point3> corners = local_corners(gem);
    std::vector<Point3> points;
    for (const std::vector<std::uint32_t>& face : facets(gem).faces) {
        for (std::size_t at = 0; at < face.size(); ++at) {
            const std::uint32_t from_index = face.at(at);
            const std::uint32_t to_index = face.at((at + 1) % face.size());
            if (from_index > to_index) {
                continue;  // The face beside it walks it the other way.
            }
            const Point3& from = corners.at(from_index);
            const Point3& to = corners.at(to_index);
            for (int step = 0; step <= kEdgeSamples; ++step) {
                const double share = static_cast<double>(step) / kEdgeSamples;
                points.push_back({.x = from.x + (share * (to.x - from.x)),
                                  .y = from.y + (share * (to.y - from.y)),
                                  .z = from.z + (share * (to.z - from.z))});
            }
        }
    }
    return points;
}

/// How high the cutter's top is: `top_extension` above the higher of the
/// stone's top, `stone_top`, and the seat's wall, `seat_height` above the
/// girdle's top, `girdle_top`.
double top_of(const CutterValues& values, double girdle_top, double stone_top) noexcept {
    return std::max(stone_top, girdle_top + values.seat_height.value()) +
           values.top_extension.value();
}

/// One side of an outline: where it starts and ends, and the normal it is
/// moved along, out of the outline.
struct Side {
    Point2 from;
    Point2 to;
    Point2 normal;
};

double dot(const Point2& lhs, const Point2& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y);
}

/// Where `before` and `after`, each moved out by `distance`, meet.
Point2 moved_corner(const Side& before, const Side& after, double distance) noexcept {
    if (before.to.x == after.from.x && before.to.y == after.from.y) {
        // They share the corner: sides that run on in one line move it
        // square to them.
        const double meet = distance / (1.0 + dot(before.normal, after.normal));
        return {.x = after.from.x + ((before.normal.x + after.normal.x) * meet),
                .y = after.from.y + ((before.normal.y + after.normal.y) * meet)};
    }
    const double turn = (before.normal.x * after.normal.y) - (before.normal.y * after.normal.x);
    if (std::abs(turn) < kCoincidence) {
        // They run on in one line, what was between them gone.
        return {.x = after.from.x + (after.normal.x * distance),
                .y = after.from.y + (after.normal.y * distance)};
    }
    const double before_at = dot(before.normal, before.from) + distance;
    const double after_at = dot(after.normal, after.from) + distance;
    return {.x = ((before_at * after.normal.y) - (after_at * before.normal.y)) / turn,
            .y = ((after_at * before.normal.x) - (before_at * after.normal.x)) / turn};
}

/// `outline` with each side moved out, square to itself, by `distance`:
/// each point moved to where its two sides, so moved, meet. In a notch (a
/// heart's cleft) the sides draw nearer and shorten: one left with less
/// than `kLeastSide` goes, and those beside it meet instead, or they would
/// cross.
Outline moved_out(const Outline& outline, double distance) {
    const std::vector<Point2>& points = outline.points;
    std::vector<Side> sides;
    sides.reserve(points.size());
    for (std::size_t at = 0; at < points.size(); ++at) {
        const Point2& from = points.at(at);
        const Point2& to = points.at((at + 1) % points.size());
        const double run = std::hypot(to.x - from.x, to.y - from.y);
        // The outline runs counter-clockwise, so outside is to its right.
        sides.push_back({.from = from,
                         .to = to,
                         .normal = {.x = (to.y - from.y) / run, .y = (from.x - to.x) / run}});
    }
    constexpr std::size_t kLeastSides = 3;
    while (true) {
        const std::size_t count = sides.size();
        Outline moved;
        moved.points.reserve(count);
        for (std::size_t at = 0; at < count; ++at) {
            moved.points.push_back(
                moved_corner(sides.at((at + count - 1) % count), sides.at(at), distance));
        }
        std::vector<Side> left;
        left.reserve(count);
        for (std::size_t at = 0; at < count; ++at) {
            const Side& side = sides.at(at);
            const Point2& start = moved.points.at(at);
            const Point2& end = moved.points.at((at + 1) % count);
            // Along the side as it ran: its normal a quarter turn on.
            const double left_of_it = dot(Point2{.x = end.x - start.x, .y = end.y - start.y},
                                          Point2{.x = -side.normal.y, .y = side.normal.x});
            if (left_of_it >= kLeastSide) {
                left.push_back(side);
            }
        }
        if (left.size() == count || left.size() < kLeastSides) {
            return moved;
        }
        sides = std::move(left);
    }
}

/// `outline` scaled by `factor` about the origin.
Outline scaled(const Outline& outline, double factor) {
    Outline made;
    made.points.reserve(outline.points.size());
    for (const Point2& point : outline.points) {
        made.points.push_back({.x = point.x * factor, .y = point.y * factor});
    }
    return made;
}

/// Whether `point` is inside `outline`, or on it: an even-odd count of its
/// sides crossed by a ray from the point toward +x.
bool is_inside(const Outline& outline, const Point2& point) noexcept {
    bool inside = false;
    const std::vector<Point2>& points = outline.points;
    for (std::size_t at = 0; at < points.size(); ++at) {
        const Point2& here = points.at(at);
        const Point2& there = points.at((at + points.size() - 1) % points.size());
        if ((here.y > point.y) != (there.y > point.y)) {
            const double cross_x =
                here.x + ((point.y - here.y) * (there.x - here.x) / (there.y - here.y));
            if (point.x <= cross_x) {
                inside = !inside;
            }
        }
    }
    return inside;
}

/// The furthest `fits(by)` holds, for `by` from `least` to `most`, where it
/// holds at `least` and, once it fails, fails further on: `most` if it holds
/// there.
template <typename Fits>
double furthest_fitting(double least, double most, const Fits& fits) {
    if (fits(most)) {
        return most;
    }
    double holds = least;
    double fails = most;
    for (int halving = 0; halving < kHalvings; ++halving) {
        const double middle = (holds + fails) / 2.0;
        if (fits(middle)) {
            holds = middle;
        } else {
            fails = middle;
        }
    }
    return holds;
}

/// Where a cutter's sloping wall runs, below the girdle's bottom: at a
/// depth d below it, the wall has closed in by d / tan(angle) − `lag`, held
/// between 0 and `closing` (where it narrows into the hole). The lag is
/// what holds the pavilion, and a straight wall `lag` × tan(angle) deep
/// under the girdle makes it up.
struct Slope {
    double tangent;
    double lag;
    double closing;
};

/// The slope at the pavilion's angle of `gem`, closing in by `closing`
/// into the hole, that holds every one of `points` on the girdle's bottom
/// `girdle_bottom` or below it, its lag then lengthened by `spare` across.
/// A point holds at a closing in when `holds(point, by)`, for `by` up to
/// `most`, where the wall has closed in all the way; a `by` below 0 is the
/// slope carried on up, wider than the girdle's wall.
///
/// Each point is held by the slope carried on down past the hole, a cone
/// for a round stone: so the hole, narrower than the slope above it, holds
/// what is under it too. No lag below 0, where the girdle's clearance
/// already keeps the points further off, and none above 0 below
/// `kLeastLag`.
template <typename Holds>
Slope slope_holding(const Gem& gem, const std::vector<Point3>& points, double girdle_bottom,
                    double closing, double most, double spare, const Holds& holds) {
    const double tangent = std::tan(pavilion_angle(gem));
    double lag = std::numeric_limits<double>::lowest();
    for (const Point3& point : points) {
        const double depth = girdle_bottom - point.z;
        if (depth < -kCoincidence) {
            continue;  // Above the pavilion: the straight wall holds it.
        }
        const double run = std::max(depth, 0.0) / tangent;
        const double needed = run - lag;
        if (needed <= most && holds(point, std::max(needed, 0.0))) {
            continue;  // The slope so far holds it already.
        }
        const auto fits = [&holds, &point](double by) { return holds(point, by); };
        // Held by the wall closed in by nothing, or carried on up and out
        // until it holds the point: by the width at a time, doubled.
        double least = 0.0;
        for (int doubling = 0; doubling < kDoublings && !fits(least); ++doubling) {
            least = least == 0.0 ? -most : least * kWidening;
        }
        lag = std::max(lag, run - furthest_fitting(least, most, fits));
    }
    const double held = std::max(0.0, lag + spare);
    return {.tangent = tangent,
            .lag = held > 0.0 ? std::max(held, kLeastLag) : 0.0,
            .closing = closing};
}

/// The lowest of `corners`.
double lowest_of(const std::vector<Point3>& corners) noexcept {
    return std::ranges::min(corners | std::views::transform(&Point3::z));
}

}  // namespace

std::expected<CutterSpec, CutterError> CutterSpec::make(const CutterValues& values) noexcept {
    const double girdle = values.girdle_clearance.value();
    const double seat = values.seat_height.value();
    const double top = values.top_extension.value();
    const double pavilion = values.pavilion_clearance.value();
    const double hole = values.hole_diameter;
    const double depth = values.hole_depth.value();
    const bool finite = std::isfinite(girdle) && std::isfinite(seat) && std::isfinite(top) &&
                        std::isfinite(pavilion) && std::isfinite(hole) && std::isfinite(depth);
    if (!finite) {
        return std::unexpected{CutterError::NotFinite};
    }
    const bool in_range = within(girdle, kGirdleClearanceMinimum, kGirdleClearanceMaximum) &&
                          within(seat, 0.0, kSeatHeightMaximum) &&
                          within(top, kTopExtensionMinimum, kTopExtensionMaximum) &&
                          within(pavilion, 0.0, kPavilionClearanceMaximum) &&
                          within(hole, kHoleDiameterMinimum, kHoleDiameterMaximum) &&
                          within(depth, kHoleDepthMinimum, kHoleDepthMaximum);
    if (!in_range) {
        return std::unexpected{CutterError::OutOfRange};
    }
    return CutterSpec{values};
}

CutterSpec CutterSpec::standard() noexcept { return CutterSpec{kStandard}; }

std::optional<CutterProfile> cutter_profile(const Gem& gem, const CutterSpec& spec) {
    const CutterValues& values = spec.values();
    const double hole = values.hole_diameter * gem.size().width().value() / 2.0;
    if (const std::optional<Dome> cap = dome(gem)) {
        const double wall = (cap->width / 2.0) + values.girdle_clearance.value();
        const double top = top_of(values, 0.0, cap->height);
        const double floor = -values.pavilion_clearance.value();
        const double bottom = floor - values.hole_depth.value();
        return CutterProfile{.points = {{.radius = 0.0, .z = top},
                                        {.radius = wall, .z = top},
                                        {.radius = wall, .z = floor},
                                        {.radius = hole, .z = floor},
                                        {.radius = hole, .z = bottom},
                                        {.radius = 0.0, .z = bottom}}};
    }
    if (gem.cut() != Cut::RoundBrilliant) {
        return std::nullopt;
    }
    const std::vector<Point3> corners = local_corners(gem);
    const Outline girdle = girdle_outline(gem);
    // The girdle's facets lie outside its circle: the wall clears their
    // corners.
    const double girdle_reach =
        std::ranges::max(girdle.points | std::views::transform([](const Point2& point) {
                             return std::hypot(point.x, point.y);
                         }));
    const double wall = girdle_reach + values.girdle_clearance.value();
    const double girdle_top = gem.girdle_thickness().value() / 2.0;
    const double girdle_bottom = -girdle_top;
    const double stone_top = std::ranges::max(corners | std::views::transform(&Point3::z));
    const double top = top_of(values, girdle_top, stone_top);
    // A cone: the clearance square to its wall is this much across.
    const double spare = values.pavilion_clearance.value() / std::sin(pavilion_angle(gem));
    const Slope slope = slope_holding(gem, local_edge_points(gem), girdle_bottom, wall - hole, wall,
                                      spare, [wall](const Point3& point, double by) {
                                          return std::hypot(point.x, point.y) <= wall - by;
                                      });
    const double straight_bottom = girdle_bottom - (slope.lag * slope.tangent);
    const double narrowed = girdle_bottom - ((slope.closing + slope.lag) * slope.tangent);
    const double bottom = std::min(lowest_of(corners), narrowed) - values.hole_depth.value();
    CutterProfile profile{.points = {{.radius = 0.0, .z = top},
                                     {.radius = wall, .z = top},
                                     {.radius = wall, .z = girdle_bottom}}};
    if (slope.lag > 0.0) {
        profile.points.push_back({.radius = wall, .z = straight_bottom});
    }
    profile.points.push_back({.radius = hole, .z = narrowed});
    profile.points.push_back({.radius = hole, .z = bottom});
    profile.points.push_back({.radius = 0.0, .z = bottom});
    return profile;
}

std::optional<std::vector<CutterSection>> cutter_sections(const Gem& gem, const CutterSpec& spec) {
    if (gem.cut() == Cut::RoundBrilliant || family(gem.cut()) == CutFamily::Cabochon) {
        return std::nullopt;
    }
    const CutterValues& values = spec.values();
    const std::vector<Point3> corners = local_corners(gem);
    const Outline wall = moved_out(girdle_outline(gem), values.girdle_clearance.value());
    const double half_width = std::ranges::max(
        wall.points | std::views::transform([](const Point2& point) { return std::abs(point.y); }));
    const double hole = values.hole_diameter * gem.size().width().value() / 2.0;
    const double girdle_top = gem.girdle_thickness().value() / 2.0;
    const double girdle_bottom = -girdle_top;
    const double stone_top = std::ranges::max(corners | std::views::transform(&Point3::z));
    const double top = top_of(values, girdle_top, stone_top);
    // A wall closed in by `by` across the width is the wall scaled about the
    // centre to a half width `by` narrower; inside it is inside the wall
    // once scaled back out. It closes in all the way short of a sliver.
    //
    // Its slope is a cone over the outline, each side a flat face: from its
    // apex, `rise` up the rays through the wall's points. A point is held
    // with the clearance when it is inside and no face is nearer (#110):
    // across the width, a face of a side nearer the centre slopes steeper.
    const double clearance = values.pavilion_clearance.value();
    const double tangent = std::tan(pavilion_angle(gem));
    const double rise = tangent * half_width;
    std::vector<Vector3> rays;
    rays.reserve(wall.points.size());
    std::ranges::transform(wall.points, std::back_inserter(rays), [rise](const Point2& point) {
        return Vector3{.x = point.x, .y = point.y, .z = rise};
    });
    const auto clear = [&rays, clearance](const Vector3& from_apex) {
        for (std::size_t at = 0; at < rays.size(); ++at) {
            if (wedge_distance(from_apex, rays.at(at), rays.at((at + 1) % rays.size())) <
                clearance) {
                return false;
            }
        }
        return true;
    };
    const Slope slope = slope_holding(
        gem, local_edge_points(gem), girdle_bottom, half_width - hole, half_width - kCoincidence,
        0.0, [&wall, &clear, half_width, tangent, clearance](const Point3& point, double by) {
            const double out = half_width / (half_width - by);
            if (!is_inside(wall, {.x = point.x * out, .y = point.y * out})) {
                return false;
            }
            // Closed in by `by` at the point's height, the cone's apex is
            // this far below it.
            return clearance <= 0.0 ||
                   clear({.x = point.x, .y = point.y, .z = tangent * (half_width - by)});
        });
    const double straight_bottom = girdle_bottom - (slope.lag * slope.tangent);
    const double narrowed = girdle_bottom - ((slope.closing + slope.lag) * slope.tangent);
    const double bottom = std::min(lowest_of(corners), narrowed) - values.hole_depth.value();
    const Outline hole_outline = scaled(wall, hole / half_width);

    std::vector<CutterSection> sections{{.z = top, .outline = wall},
                                        {.z = girdle_bottom, .outline = wall}};
    if (slope.lag > 0.0) {
        sections.push_back({.z = straight_bottom, .outline = wall});
    }
    sections.push_back({.z = narrowed, .outline = hole_outline});
    sections.push_back({.z = bottom, .outline = hole_outline});
    return sections;
}

}  // namespace lilivy::core
