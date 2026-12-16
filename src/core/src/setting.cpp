// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/setting.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <numbers>
#include <numeric>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/spacing.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

namespace {

// The standard spec's numbers (docs/settings.md).

/// Round and oval stones take 4 prongs below this width, 6 from it.
constexpr double kSixProngWidth = 6.0;
constexpr std::uint32_t kFewProngs = 4;
constexpr std::uint32_t kManyProngs = 6;
/// The wire: 0.6 mm up to 3 mm wide, 1.0 mm from 6.5 mm, a straight line
/// between.
constexpr double kThinWire = 0.6;
constexpr double kThickWire = 1.0;
constexpr double kThinWireWidth = 3.0;
constexpr double kThickWireWidth = 6.5;
/// The gallery: its centre half way down the prongs, its wire this share
/// of the prongs'.
constexpr double kGalleryDepthShare = 0.5;
constexpr double kGalleryWireShare = 0.7;

/// A rounded corner's points are no further apart than this much of its
/// turn, in radians (15°).
constexpr double kArcStep = std::numbers::pi / 12.0;

/// A turn smaller than this, in radians, is no corner: the point is left
/// as it is.
constexpr double kStraight = 1e-9;

/// The most of a side a rounded corner at either end of it may take: less
/// than half, so that two corners never meet in one point.
constexpr double kRoomShare = 0.45;

/// Half: of a side, to its middle; of a step, the turn the prongs of a
/// round stone and of an oval start at.
constexpr double kHalf = 0.5;

/// How much further out each try to clear a cleft reaches than the last.
constexpr double kWidening = 2.0;

/// How far apart two points of a gallery's line are at least, as a share of
/// the prong wire's radius.
constexpr double kApart = 1e-3;

/// Enough halvings to find a seat's offset to far below `kCoincidence`, on
/// a stone of 30 mm.
constexpr int kHalvings = 80;

/// How near, in millimetres along a corner's diagonal, two points of the
/// outline tie for the furthest: the two ends of an emerald's cut corner.
constexpr double kCornerTie = 1e-6;

bool within(double value, double least, double most) noexcept {
    return value >= least && value <= most;
}

struct Vector2 {
    double x;
    double y;
};

Vector2 between(const Point2& from, const Point2& to) noexcept {
    return {.x = to.x - from.x, .y = to.y - from.y};
}

double length(const Vector2& vector) noexcept { return std::hypot(vector.x, vector.y); }

Vector2 unit(const Vector2& vector) noexcept {
    const double size = length(vector);
    return {.x = vector.x / size, .y = vector.y / size};
}

Point2 moved(const Point2& point, const Vector2& along, double by) noexcept {
    return {.x = point.x + (along.x * by), .y = point.y + (along.y * by)};
}

double cross(const Vector2& lhs, const Vector2& rhs) noexcept {
    return (lhs.x * rhs.y) - (lhs.y * rhs.x);
}

double dot(const Vector2& lhs, const Vector2& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y);
}

/// The outward normal of a side running along `direction` of an outline
/// that runs counter-clockwise: the direction turned a quarter clockwise.
Vector2 outward(const Vector2& direction) noexcept { return {.x = direction.y, .y = -direction.x}; }

/// A closed outline walked by arc length.
class Walk final {
public:
    explicit Walk(const Outline& outline) : points_{outline.points} {
        starts_.reserve(points_.size() + 1);
        double run = 0.0;
        for (std::size_t index = 0; index < points_.size(); ++index) {
            starts_.push_back(run);
            run += length(between(points_[index], next(index)));
        }
        starts_.push_back(run);
    }

    [[nodiscard]] std::size_t size() const noexcept { return points_.size(); }
    [[nodiscard]] double total() const noexcept { return starts_.back(); }
    [[nodiscard]] const Point2& at(std::size_t index) const noexcept { return points_[index]; }
    [[nodiscard]] const Point2& next(std::size_t index) const noexcept {
        return points_[(index + 1) % points_.size()];
    }
    /// How far along the outline its point `index` is.
    [[nodiscard]] double start(std::size_t index) const noexcept { return starts_[index]; }

    /// The unit direction of side `index`, from its point to the next.
    [[nodiscard]] Vector2 side(std::size_t index) const noexcept {
        return unit(between(at(index), next(index)));
    }

    /// The point `along` the outline from its first point, and its outward
    /// direction: a side's normal, or at a point the bisector of the two
    /// sides' normals.
    struct Place {
        Point2 point;
        Vector2 normal;
    };

    [[nodiscard]] Place place(double along) const noexcept {
        const double total_length = total();
        double wrapped = std::fmod(along, total_length);
        if (wrapped < 0.0) {
            wrapped += total_length;
        }
        const auto after = std::ranges::upper_bound(starts_, wrapped);
        const auto index = static_cast<std::size_t>(
            std::max<std::ptrdiff_t>(0, std::distance(starts_.begin(), after) - 1));
        const std::size_t side_index = std::min(index, size() - 1);
        const double into = wrapped - starts_[side_index];
        const double side_length = starts_[side_index + 1] - starts_[side_index];
        const Vector2 direction = side(side_index);
        const Point2 point = moved(at(side_index), direction, into);
        if (into <= kCoincidence) {
            return {.point = at(side_index), .normal = corner_normal(side_index)};
        }
        if (side_length - into <= kCoincidence) {
            const std::size_t corner = (side_index + 1) % size();
            return {.point = at(corner), .normal = corner_normal(corner)};
        }
        return {.point = point, .normal = outward(direction)};
    }

    /// The bisector of the normals of the two sides that meet at point
    /// `index`.
    [[nodiscard]] Vector2 corner_normal(std::size_t index) const noexcept {
        const Vector2 before = outward(side((index + size() - 1) % size()));
        const Vector2 after = outward(side(index));
        return unit({.x = before.x + after.x, .y = before.y + after.y});
    }

    /// The point of the outline nearest `point`.
    [[nodiscard]] Point2 nearest(const Point2& point) const noexcept {
        Point2 best = at(0);
        double reach = std::numeric_limits<double>::infinity();
        for (std::size_t index = 0; index < size(); ++index) {
            const Vector2 along = between(at(index), next(index));
            const Vector2 to = between(at(index), point);
            const double share = std::clamp(dot(to, along) / dot(along, along), 0.0, 1.0);
            const Point2 foot = moved(at(index), along, share);
            if (const double gap = length(between(foot, point)); gap < reach) {
                reach = gap;
                best = foot;
            }
        }
        return best;
    }

    /// How far `point` is from the outline.
    [[nodiscard]] double distance(const Point2& point) const noexcept {
        return length(between(nearest(point), point));
    }

    /// How far along the outline the ray from the origin along `direction`
    /// first leaves it.
    [[nodiscard]] double where_ray_leaves(const Vector2& direction) const noexcept {
        double best = 0.0;
        double reach = -1.0;
        for (std::size_t index = 0; index < size(); ++index) {
            const Vector2 along = between(at(index), next(index));
            const double across = cross(direction, along);
            if (std::abs(across) <= 0.0) {
                continue;
            }
            const Vector2 to{.x = at(index).x, .y = at(index).y};
            // origin + ray · direction = at + share · along
            const double ray = cross(to, along) / across;
            const double share = cross(to, direction) / across;
            if (ray > 0.0 && share >= 0.0 && share <= 1.0 && ray > reach) {
                reach = ray;
                best = start(index) + (share * length(along));
            }
        }
        return best;
    }

private:
    std::vector<Point2> points_;
    std::vector<double> starts_;
};

/// The point outside `walk`'s outline from `place` along its normal that
/// is `radius` from the outline: in a convex corner or along a side, the
/// radius out; in a cleft, as far as clears both sides.
Point2 seat_of(const Walk& walk, const Walk::Place& place, double radius) noexcept {
    double low = 0.0;
    double high = radius;
    while (walk.distance(moved(place.point, place.normal, high)) < radius) {
        low = high;
        high *= kWidening;
    }
    for (int halving = 0; halving < kHalvings; ++halving) {
        const double middle = (low + high) / 2.0;
        if (walk.distance(moved(place.point, place.normal, middle)) < radius) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return moved(place.point, place.normal, high);
}

/// The index of the outline's point furthest along `direction`.
std::size_t furthest(const Walk& walk, const Vector2& direction) noexcept {
    std::size_t best = 0;
    for (std::size_t index = 1; index < walk.size(); ++index) {
        if (dot(between({}, walk.at(index)), direction) >
            dot(between({}, walk.at(best)), direction)) {
            best = index;
        }
    }
    return best;
}

/// How far along the outline the corner toward `diagonal` is: its point
/// furthest along it, or the middle of the side between two that tie (an
/// emerald's cut corner, square to the diagonal).
double corner_along(const Walk& walk, const Vector2& diagonal) noexcept {
    const std::size_t best = furthest(walk, diagonal);
    const double reach = dot(between({}, walk.at(best)), diagonal);
    const std::size_t after = (best + 1) % walk.size();
    const std::size_t before = (best + walk.size() - 1) % walk.size();
    const auto ties = [&](std::size_t index) {
        return reach - dot(between({}, walk.at(index)), diagonal) <= kCornerTie;
    };
    if (ties(after)) {
        return walk.start(best) + (length(between(walk.at(best), walk.at(after))) * kHalf);
    }
    if (ties(before)) {
        return walk.start(before) + (length(between(walk.at(before), walk.at(best))) * kHalf);
    }
    return walk.start(best);
}

/// Where along the outline `cut` must have a prong: its points and its
/// corners, in no order.
std::vector<double> anchors(Cut cut, const Walk& walk) {
    const Vector2 along_x{.x = 1.0, .y = 0.0};
    switch (cut) {
        case Cut::Pear:
        case Cut::Heart:
            return {walk.start(furthest(walk, along_x))};
        case Cut::Marquise:
            return {walk.start(furthest(walk, along_x)),
                    walk.start(furthest(walk, {.x = -1.0, .y = 0.0}))};
        case Cut::Cushion:
        case Cut::Emerald:
        case Cut::Asscher:
        case Cut::Baguette:
        case Cut::Princess: {
            std::vector<double> corners;
            for (const double x : {1.0, -1.0}) {
                for (const double y : {1.0, -1.0}) {
                    corners.push_back(corner_along(walk, {.x = x, .y = y}));
                }
            }
            return corners;
        }
        case Cut::RoundBrilliant:
        case Cut::Oval:
        case Cut::RoundCabochon:
        case Cut::OvalCabochon:
            return {};
    }
    return {};
}

/// Where along the outline `count` prongs go, given `fixed` (sorted) that
/// must have one each: the rest in the stretches between, each taking its
/// share of them by length, the largest remainders first, spaced evenly
/// within it.
std::vector<double> spread(std::vector<double> fixed, std::size_t count, double total) {
    std::ranges::sort(fixed);
    const std::size_t rest = count > fixed.size() ? count - fixed.size() : 0;
    const std::size_t stretches = fixed.size();
    std::vector<double> lengths;
    lengths.reserve(stretches);
    for (std::size_t index = 0; index < stretches; ++index) {
        const double next = index + 1 < stretches ? fixed[index + 1] : fixed.front() + total;
        lengths.push_back(next - fixed[index]);
    }
    std::vector<std::size_t> shares(stretches, 0);
    std::vector<double> remainders(stretches, 0.0);
    std::size_t given = 0;
    for (std::size_t index = 0; index < stretches; ++index) {
        const double exact = static_cast<double>(rest) * lengths[index] / total;
        shares[index] = static_cast<std::size_t>(std::floor(exact));
        remainders[index] = exact - std::floor(exact);
        given += shares[index];
    }
    std::vector<std::size_t> order(stretches);
    for (std::size_t index = 0; index < stretches; ++index) {
        order[index] = index;
    }
    std::ranges::stable_sort(order, [&remainders](std::size_t lhs, std::size_t rhs) {
        return remainders[lhs] > remainders[rhs];
    });
    for (std::size_t index = 0; given < rest; ++index, ++given) {
        ++shares[order[index % stretches]];
    }
    std::vector<double> places;
    for (std::size_t index = 0; index < stretches; ++index) {
        places.push_back(fixed[index]);
        const double step = lengths[index] / static_cast<double>(shares[index] + 1);
        for (std::size_t share = 1; share <= shares[index]; ++share) {
            places.push_back(fixed[index] + (step * static_cast<double>(share)));
        }
    }
    return places;
}

/// The highest point of `gem` above its girdle plane, and the lowest
/// below it, in its own frame.
struct Heights {
    double top;
    double bottom;
};

Heights heights_of(const Gem& gem) {
    if (const std::optional<Dome> cap = dome(gem)) {
        return {.top = cap->height, .bottom = 0.0};
    }
    const Frame& frame = gem.frame();
    double top = 0.0;
    double bottom = 0.0;
    for (const Point3& point : facets(gem).positions) {
        const double z = ((point.x - frame.origin().x) * frame.z().x) +
                         ((point.y - frame.origin().y) * frame.z().y) +
                         ((point.z - frame.origin().z) * frame.z().z);
        top = std::max(top, z);
        bottom = std::min(bottom, z);
    }
    return {.top = top, .bottom = bottom};
}

bool is_round(Cut cut) noexcept { return cut == Cut::RoundBrilliant || cut == Cut::RoundCabochon; }

/// How far `gem`'s girdle outline of `points` points may lie inside the
/// stone's true edge: a cabochon's base is an ellipse its outline only
/// passes through (`girdle_outline`), each chord inside the curve by up to
/// its sagitta, at most half the length's (1 − cos(π / points)); every
/// other cut's outline is its girdle.
double chord_gap(const Gem& gem, std::size_t points) noexcept {
    if (family(gem.cut()) != CutFamily::Cabochon || points == 0) {
        return 0.0;
    }
    const double reach = std::max(gem.size().length().value(), gem.size().width().value()) / 2.0;
    return reach * (1.0 - std::cos(std::numbers::pi / static_cast<double>(points)));
}

/// The standard prong count of `gem` (`ProngSpec::standard`).
std::uint32_t standard_count(const Gem& gem) noexcept {
    switch (gem.cut()) {
        case Cut::RoundBrilliant:
        case Cut::Oval:
        case Cut::RoundCabochon:
        case Cut::OvalCabochon:
            return gem.size().width().value() < kSixProngWidth ? kFewProngs : kManyProngs;
        case Cut::Pear:
        case Cut::Marquise:
        case Cut::Heart:
            return kManyProngs;
        case Cut::Cushion:
        case Cut::Emerald:
        case Cut::Asscher:
        case Cut::Baguette:
        case Cut::Princess:
            break;
    }
    return kFewProngs;
}

/// `gem`'s standard prongs of `wire` mm: the tip a wire's diameter above
/// the stone, the feet at its lowest point or a wire below the girdle.
ProngValues standard_values(const Gem& gem, double wire) {
    // The facets' lowest point below the girdle's bottom; a cabochon's base
    // is its bottom.
    const double half_girdle = gem.girdle_thickness().value() / 2.0;
    const double depth = -heights_of(gem).bottom - half_girdle;
    const double sink =
        std::clamp(std::max(depth, wire), ProngSpec::kSinkMinimum, ProngSpec::kSinkMaximum);
    return {.count = standard_count(gem),
            .wire = Millimetres{wire},
            .height = Millimetres{wire},
            .sink = Millimetres{sink},
            .tip = ProngTip::Round};
}

// A halo's numbers (docs/settings.md).

/// A halo line's arcs are drawn as chords of no more than this much of
/// their turn, in radians (5°).
constexpr double kHaloArcStep = std::numbers::pi / 36.0;

/// Before what would come too near is cut away, the halo line's pieces are
/// no longer than this share of its distance from the outline: short
/// enough that no piece passes through a cleft's crossing whole.
constexpr double kHaloPiece = 0.125;

/// How much nearer the outline than its distance a point of the halo line
/// may be, as a share of that distance, and still be on it: a side moved
/// out is that distance from it only to rounding.
constexpr double kHaloSlack = 1e-9;

/// A ring of fewer halo stones is none.
constexpr std::size_t kFewestHaloStones = 3;

/// How many sides ahead a side of the halo line is checked for a crossing:
/// a cleft's loop spans two or three.
constexpr std::size_t kLoopReach = 16;

/// How far, in rail wires, the halo's prongs reach below the stones'
/// lowest point at least: a wire for the rail under the stones, and half
/// a wire more for the prongs' feet below the rail.
constexpr double kRailBelow = 1.5;

/// How far a halo's prongs stand off the stones' girdles, in millimetres:
/// 5 µm, nothing a setter would see, but no exact touch, which the
/// kernel's booleans misread (a stone it then finds wholly inside the
/// frame).
constexpr double kProngClearance = 0.005;

/// A halo stone: a round brilliant `stone` across of `material` at `frame`.
std::expected<Gem, GemError> halo_stone(Millimetres stone, GemMaterial material,
                                        const Frame& frame) noexcept {
    return GemSize::diameter(stone).and_then(
        [&](const GemSize& size) { return Gem::make(Cut::RoundBrilliant, size, material, frame); });
}

/// How far `outline`'s furthest point is from its centre: a round
/// brilliant's girdle polygon, tangent to its circle, reaches a little
/// past the radius at its corners.
double reach_of(const Outline& outline) noexcept {
    return std::accumulate(outline.points.begin(), outline.points.end(), 0.0,
                           [](double reach, const Point2& point) {
                               return std::max(reach, std::hypot(point.x, point.y));
                           });
}

/// How far a halo stone of `halo`'s girdle reaches from its centre.
double stone_reach(const HaloSpec& halo) {
    const auto probe = halo_stone(halo.values().stone, GemMaterial::Diamond, Frame::world());
    // `HaloSpec` holds a size every gem takes; half of it is the least the
    // polygon reaches.
    return probe ? reach_of(girdle_outline(*probe)) : halo.values().stone.value() * kHalf;
}

/// Each side of `walk`'s outline moved out by `reach`, and round each
/// convex corner an arc of `reach` about it, drawn as chords that touch
/// the arc so that none comes nearer the corner; where the outline turns
/// in, the two moved sides' ends, to be cut back where they cross.
std::vector<Point2> moved_out(const Walk& walk, double reach) {
    const std::size_t count = walk.size();
    std::vector<Point2> raw;
    for (std::size_t index = 0; index < count; ++index) {
        const Vector2 before = outward(walk.side((index + count - 1) % count));
        const Vector2 after = outward(walk.side(index));
        const Point2& corner = walk.at(index);
        raw.push_back(moved(corner, before, reach));
        const double turn = std::atan2(cross(before, after), dot(before, after));
        if (turn > kStraight) {
            const auto steps = static_cast<int>(std::ceil(turn / kHaloArcStep));
            const double step = turn / steps;
            const double from = std::atan2(before.y, before.x);
            const double out = reach / std::cos(step / 2.0);
            for (int at = 0; at < steps; ++at) {
                const double angle = from + (step * (static_cast<double>(at) + kHalf));
                raw.push_back({.x = corner.x + (out * std::cos(angle)),
                               .y = corner.y + (out * std::sin(angle))});
            }
        }
        raw.push_back(moved(corner, after, reach));
    }
    return raw;
}

/// The closed polygon `raw` with every side cut into pieces no longer than
/// `piece`.
std::vector<Point2> in_pieces(const std::vector<Point2>& raw, double piece) {
    std::vector<Point2> dense;
    for (std::size_t index = 0; index < raw.size(); ++index) {
        const Point2& from = raw[index];
        const Vector2 along = between(from, raw[(index + 1) % raw.size()]);
        const auto parts =
            static_cast<std::size_t>(std::max(1.0, std::ceil(length(along) / piece)));
        for (std::size_t part = 0; part < parts; ++part) {
            dense.push_back(
                moved(from, along, static_cast<double>(part) / static_cast<double>(parts)));
        }
    }
    return dense;
}

/// The last point from `kept` toward `dropped` that is `least` or further
/// from `walk`'s outline.
Point2 crossing(const Walk& walk, const Point2& kept, const Point2& dropped,
                double least) noexcept {
    const Vector2 along = between(kept, dropped);
    double low = 0.0;
    double high = 1.0;
    for (int halving = 0; halving < kHalvings; ++halving) {
        const double middle = (low + high) / 2.0;
        if (walk.distance(moved(kept, along, middle)) >= least) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return moved(kept, along, low);
}

/// The closed polygon `dense` with what comes nearer `walk`'s outline than
/// `least` cut away, each cut ending where the polygon crosses that
/// distance: what a cleft's moved sides make of themselves where they
/// cross. Empty if no point is that far.
Outline cut_back(const Walk& walk, const std::vector<Point2>& dense, double least) {
    const std::size_t count = dense.size();
    std::vector<std::uint8_t> keep(count, 0);
    std::ranges::transform(dense, keep.begin(), [&](const Point2& point) {
        return static_cast<std::uint8_t>(walk.distance(point) >= least);
    });
    const auto first = std::ranges::find(keep, std::uint8_t{1});
    Outline line;
    if (first == keep.end()) {
        return line;
    }
    const auto push = [&line](const Point2& point) {
        if (line.points.empty() || length(between(line.points.back(), point)) > kCoincidence) {
            line.points.push_back(point);
        }
    };
    const auto start = static_cast<std::size_t>(std::distance(keep.begin(), first));
    for (std::size_t step = 0; step < count; ++step) {
        const std::size_t index = (start + step) % count;
        const std::size_t next = (index + 1) % count;
        if (keep[index] != 0) {
            push(dense[index]);
            if (keep[next] == 0) {
                push(crossing(walk, dense[index], dense[next], least));
            }
        } else if (keep[next] != 0) {
            push(crossing(walk, dense[next], dense[index], least));
        }
    }
    while (line.points.size() > 1 &&
           length(between(line.points.back(), line.points.front())) <= kCoincidence) {
        line.points.pop_back();
    }
    return line;
}

/// Where the segment from `a` to `b` crosses the one from `c` to `d`, each
/// inside the other's ends; none if they do not, or are parallel.
std::optional<Point2> crossing_of(const Point2& a, const Point2& b, const Point2& c,
                                  const Point2& d) noexcept {
    const Vector2 first = between(a, b);
    const Vector2 second = between(c, d);
    const double across = cross(first, second);
    if (std::abs(across) <= 0.0) {
        return std::nullopt;
    }
    const Vector2 to = between(a, c);
    const double along_first = cross(to, second) / across;
    const double along_second = cross(to, first) / across;
    if (along_first > 0.0 && along_first < 1.0 && along_second > 0.0 && along_second < 1.0) {
        return moved(a, first, along_first);
    }
    return std::nullopt;
}

/// `line` with every small loop it makes cut out: where a side crosses one
/// of the `kLoopReach` sides after it, the points between give way to the
/// crossing. The cut back leaves such a loop where a cleft's two arms meet:
/// each arm's kept points reach a little past the cusp, the arcs being
/// drawn outside their circles.
Outline without_loops(Outline line) {
    bool cut = true;
    while (cut && line.points.size() > 3) {
        cut = false;
        const std::size_t count = line.points.size();
        const std::size_t reach = std::min(kLoopReach, count - 2);
        for (std::size_t index = 0; index < count && !cut; ++index) {
            for (std::size_t ahead = 2; ahead <= reach && !cut; ++ahead) {
                const std::size_t other = (index + ahead) % count;
                const auto met = crossing_of(line.points[index], line.points[(index + 1) % count],
                                             line.points[other], line.points[(other + 1) % count]);
                if (!met) {
                    continue;
                }
                // Keep from the side after `other` round to `index`, then
                // the crossing.
                Outline kept;
                kept.points.reserve(count - ahead + 1);
                for (std::size_t step = 1; step <= count - ahead; ++step) {
                    kept.points.push_back(line.points[(other + step) % count]);
                }
                kept.points.push_back(*met);
                line = std::move(kept);
                cut = true;
            }
        }
    }
    return line;
}

/// `line` begun where it crosses the +x axis, in the same order.
Outline from_x_axis(const Outline& line) {
    if (line.points.size() < 3) {
        return line;
    }
    const Walk walk{line};
    const double along = walk.where_ray_leaves({.x = 1.0, .y = 0.0});
    std::size_t side = 0;
    while (side + 1 < walk.size() && walk.start(side + 1) <= along) {
        ++side;
    }
    Outline turned;
    turned.points.reserve(walk.size() + 1);
    const auto push = [&turned](const Point2& point) {
        if (turned.points.empty() || length(between(turned.points.back(), point)) > kCoincidence) {
            turned.points.push_back(point);
        }
    };
    push(walk.place(along).point);
    for (std::size_t step = 1; step <= walk.size(); ++step) {
        push(walk.at((side + step) % walk.size()));
    }
    while (turned.points.size() > 1 &&
           length(between(turned.points.back(), turned.points.front())) <= kCoincidence) {
        turned.points.pop_back();
    }
    return turned;
}

}  // namespace

std::expected<ProngSpec, SettingError> ProngSpec::make(const ProngValues& values) noexcept {
    const double wire = values.wire.value();
    const double height = values.height.value();
    const double sink = values.sink.value();
    if (!std::isfinite(wire) || !std::isfinite(height) || !std::isfinite(sink)) {
        return std::unexpected(SettingError::NotFinite);
    }
    const bool fits = values.count >= kCountMinimum && values.count <= kCountMaximum &&
                      within(wire, kWireMinimum, kWireMaximum) &&
                      within(height, 0.0, kHeightMaximum) &&
                      within(sink, kSinkMinimum, kSinkMaximum);
    if (!fits) {
        return std::unexpected(SettingError::OutOfRange);
    }
    return ProngSpec{values};
}

ProngSpec ProngSpec::standard(const Gem& gem) {
    const double share = std::clamp(
        (gem.size().width().value() - kThinWireWidth) / (kThickWireWidth - kThinWireWidth), 0.0,
        1.0);
    return ProngSpec{standard_values(gem, kThinWire + (share * (kThickWire - kThinWire)))};
}

std::expected<ProngSpec, SettingError> ProngSpec::standard(const Gem& gem, Millimetres wire) {
    return make(standard_values(gem, wire.value()));
}

std::uint32_t least_prongs(Cut cut) noexcept {
    switch (cut) {
        case Cut::Cushion:
        case Cut::Emerald:
        case Cut::Asscher:
        case Cut::Baguette:
        case Cut::Princess:
            return kFewProngs;
        case Cut::RoundBrilliant:
        case Cut::Oval:
        case Cut::Pear:
        case Cut::Marquise:
        case Cut::Heart:
        case Cut::RoundCabochon:
        case Cut::OvalCabochon:
            return ProngSpec::kCountMinimum;
    }
    return ProngSpec::kCountMinimum;
}

std::vector<ProngPlacement> prong_placements(const Gem& gem, const ProngSpec& spec) {
    const ProngValues& values = spec.values();
    const Walk walk{girdle_outline(gem)};
    const std::size_t count = std::max(values.count, least_prongs(gem.cut()));
    const double step = 1.0 / static_cast<double>(count);

    std::vector<Walk::Place> places;
    if (is_round(gem.cut())) {
        // Straight out from the axis: the seats evenly about it, whatever
        // facet of the girdle each meets.
        for (std::size_t index = 0; index < count; ++index) {
            const double turn =
                2.0 * std::numbers::pi * (static_cast<double>(index) + kHalf) * step;
            const Vector2 out{.x = std::cos(turn), .y = std::sin(turn)};
            places.push_back(
                {.point = walk.place(walk.where_ray_leaves(out)).point, .normal = out});
        }
    } else if (std::vector<double> fixed = anchors(gem.cut(), walk); !fixed.empty()) {
        const std::vector<double> spread_out = spread(std::move(fixed), count, walk.total());
        std::ranges::transform(spread_out, std::back_inserter(places),
                               [&walk](double along) { return walk.place(along); });
    } else {
        // From where the outline crosses +x, which may be the middle of a
        // girdle facet.
        const double first = walk.where_ray_leaves({.x = 1.0, .y = 0.0});
        for (std::size_t index = 0; index < count; ++index) {
            places.push_back(
                walk.place(first + (walk.total() * (static_cast<double>(index) + kHalf) * step)));
        }
    }

    const Frame& frame = gem.frame();
    const double radius = (values.wire.value() / 2.0) + chord_gap(gem, walk.size());
    const double half_girdle = gem.girdle_thickness().value() / 2.0;
    const double foot = -half_girdle - values.sink.value();
    const double tip = heights_of(gem).top + values.height.value();
    std::vector<ProngPlacement> placements;
    placements.reserve(places.size());
    for (const Walk::Place& place : places) {
        const Point2 seat = seat_of(walk, place, radius);
        placements.push_back({.foot = frame.place({.x = seat.x, .y = seat.y, .z = foot}),
                              .seat = frame.place({.x = seat.x, .y = seat.y, .z = 0.0}),
                              .tip = frame.place({.x = seat.x, .y = seat.y, .z = tip}),
                              .axis = frame.z()});
    }
    return placements;
}

GalleryValues standard_gallery(const ProngSpec& spec) noexcept {
    const ProngValues& values = spec.values();
    return {.height = Millimetres{values.sink.value() * kGalleryDepthShare},
            .wire = Millimetres{
                std::max(kGalleryWireMinimum, values.wire.value() * kGalleryWireShare)}};
}

std::expected<GalleryValues, SettingError> check_gallery(const ProngSpec& spec,
                                                         const GalleryValues& gallery) noexcept {
    const double height = gallery.height.value();
    const double wire = gallery.wire.value();
    if (!std::isfinite(height) || !std::isfinite(wire)) {
        return std::unexpected(SettingError::NotFinite);
    }
    if (!within(height, 0.0, spec.values().sink.value()) ||
        !within(wire, kGalleryWireMinimum, spec.values().wire.value())) {
        return std::unexpected(SettingError::OutOfRange);
    }
    return gallery;
}

Outline gallery_outline(const Gem& gem, const ProngSpec& spec) {
    const Walk walk{girdle_outline(gem)};
    const std::size_t count = walk.size();
    // Through the prongs' axes, as `prong_placements` sets them.
    const double radius = (spec.values().wire.value() / 2.0) + chord_gap(gem, count);

    // Each side moved out by the radius, as a line: a point and a
    // direction.
    struct Line {
        Point2 from;
        Vector2 direction;
        double length;
    };
    std::vector<Line> sides;
    sides.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const Vector2 direction = walk.side(index);
        sides.push_back({.from = moved(walk.at(index), outward(direction), radius),
                         .direction = direction,
                         .length = length(between(walk.at(index), walk.next(index)))});
    }

    // At each point the two moved sides meet (or would), and the corner
    // is rounded with an arc of the radius tangent to both, as far as half
    // of either side allows.
    Outline made;
    for (std::size_t index = 0; index < count; ++index) {
        const Line& before = sides[(index + count - 1) % count];
        const Line& after = sides[index];
        const double turn = std::atan2(cross(before.direction, after.direction),
                                       dot(before.direction, after.direction));
        const Point2 corner =
            moved(walk.at(index), walk.corner_normal(index), radius / std::cos(turn / 2.0));
        if (std::abs(turn) <= kStraight) {
            made.points.push_back(corner);
            continue;
        }
        const double half = std::tan(std::abs(turn) / 2.0);
        const double room = std::min(before.length, after.length) * kRoomShare;
        const double rounding = std::min(radius, room / half);
        const double reach = rounding * half;
        const Point2 enter = moved(corner, before.direction, -reach);
        // The arc's centre is on the side the outline turns to: inside a
        // convex corner (the girdle's point itself), outside in a cleft.
        const double side = turn > 0.0 ? -1.0 : 1.0;
        const Vector2 out = outward(before.direction);
        const Point2 centre = moved(enter, out, side * rounding);
        const double from = std::atan2(enter.y - centre.y, enter.x - centre.x);
        const auto steps = static_cast<int>(std::ceil(std::abs(turn) / kArcStep));
        for (int at = 0; at <= steps; ++at) {
            const double angle = from + (turn * static_cast<double>(at) / steps);
            made.points.push_back({.x = centre.x + (rounding * std::cos(angle)),
                                   .y = centre.y + (rounding * std::sin(angle))});
        }
    }
    // In a cleft narrower than the wire, a side moved out comes nearer the
    // sides across it than the radius: such a point goes straight out from
    // the outline's nearest point to the radius, and a point that lands on
    // the one before it is dropped.
    Outline cleared;
    cleared.points.reserve(made.points.size());
    for (const Point2& point : made.points) {
        Point2 out = point;
        const Point2 foot = walk.nearest(point);
        if (const double gap = length(between(foot, point)); gap < radius) {
            out = moved(foot, unit(between(foot, point)), radius);
        }
        if (cleared.points.empty() ||
            length(between(cleared.points.back(), out)) > kApart * radius) {
            cleared.points.push_back(out);
        }
    }
    while (cleared.points.size() > 1 &&
           length(between(cleared.points.back(), cleared.points.front())) <= kApart * radius) {
        cleared.points.pop_back();
    }
    return cleared;
}

std::expected<HaloSpec, SettingError> HaloSpec::make(const HaloValues& values) noexcept {
    const double stone = values.stone.value();
    const double centre_gap = values.centre_gap.value();
    const double stone_gap = values.stone_gap.value();
    const double depth = values.depth.value();
    if (!std::isfinite(stone) || !std::isfinite(centre_gap) || !std::isfinite(stone_gap) ||
        !std::isfinite(depth)) {
        return std::unexpected(SettingError::NotFinite);
    }
    const bool fits = within(stone, kStoneMinimum, kStoneMaximum) &&
                      within(centre_gap, 0.0, kGapMaximum) && within(stone_gap, 0.0, kGapMaximum) &&
                      within(depth, 0.0, kDepthMaximum);
    if (!fits) {
        return std::unexpected(SettingError::OutOfRange);
    }
    return HaloSpec{values};
}

std::expected<HaloSpec, SettingError> HaloSpec::standard(Millimetres stone) noexcept {
    return make({.stone = stone,
                 .centre_gap = Millimetres{kStandardGap},
                 .stone_gap = Millimetres{kStandardGap},
                 .depth = Millimetres{0.0}});
}

Outline halo_line(const Gem& centre, const HaloSpec& halo) {
    const Walk walk{girdle_outline(centre)};
    const double reach =
        halo.values().centre_gap.value() + stone_reach(halo) + chord_gap(centre, walk.size());
    return from_x_axis(without_loops(cut_back(
        walk, in_pieces(moved_out(walk, reach), reach * kHaloPiece), reach * (1.0 - kHaloSlack))));
}

std::expected<HaloLayout, SettingError> halo_stations(const Gem& centre, const HaloSpec& halo,
                                                      const ProngSpec& prongs) {
    const HaloValues& values = halo.values();
    const ProngValues& prong = prongs.values();
    const Frame& frame = centre.frame();
    const auto probe = halo_stone(values.stone, centre.material(), Frame::world());
    if (!probe) {
        return std::unexpected(SettingError::NotFinite);
    }
    const double reach = reach_of(girdle_outline(*probe));
    const Heights heights = heights_of(*probe);
    const double half_girdle = probe->girdle_thickness().value() / 2.0;

    // Heights in the centre's frame: the halo's girdle plane, the prongs'
    // feet (a rail's width below the stones at least) and tips, and the
    // rail's centre: the feet a rail's radius below its bottom, so that
    // no prong ends flush with the rail.
    const double plane = -values.depth.value();
    const double rail_wire = standard_gallery(prongs).wire.value();
    const double sink =
        std::max(prong.sink.value(), -heights.bottom - half_girdle + (rail_wire * kRailBelow));
    const double foot = plane - half_girdle - sink;
    const double tip = plane + heights.top + prong.height.value();
    const auto rail_frame =
        Frame::make(frame.place({.x = 0.0, .y = 0.0, .z = foot + rail_wire}), frame.z(), frame.x());
    if (!rail_frame) {
        return std::unexpected(SettingError::NotFinite);
    }
    HaloLayout layout{.stones = {},
                      .prongs = {},
                      .rail = {},
                      .rail_frame = *rail_frame,
                      .rail_wire = Millimetres{rail_wire}};

    const Outline line = halo_line(centre, halo);
    std::vector<Point3> points;
    points.reserve(line.points.size());
    std::ranges::transform(line.points, std::back_inserter(points), [](const Point2& point) {
        return Point3{.x = point.x, .y = point.y, .z = 0.0};
    });
    const std::vector<Station> stations =
        space_along(points, true, Millimetres{2.0 * reach}, values.stone_gap);
    if (stations.size() < kFewestHaloStones) {
        return layout;
    }

    layout.stones.reserve(stations.size());
    for (const Station& station : stations) {
        const Point3 at = frame.place({.x = station.at.x, .y = station.at.y, .z = plane});
        const Point3 ahead = frame.place({.x = station.at.x + station.tangent.x,
                                          .y = station.at.y + station.tangent.y,
                                          .z = plane});
        const auto placed = Frame::make(
            at, frame.z(), {.x = ahead.x - at.x, .y = ahead.y - at.y, .z = ahead.z - at.z});
        if (!placed) {
            return std::unexpected(SettingError::NotFinite);
        }
        const auto stone = halo_stone(values.stone, centre.material(), *placed);
        if (!stone) {
            return std::unexpected(SettingError::NotFinite);
        }
        layout.stones.push_back(*stone);
    }

    // Each prong between two neighbours, out from the middle of the chord
    // joining their centres until its wire stands `kProngClearance` off
    // both girdles' widest reach; none can where the gap is wider.
    const double clear = reach + (prong.wire.value() / 2.0) + kProngClearance;
    layout.prongs.reserve(stations.size());
    layout.rail.points.reserve(stations.size());
    for (std::size_t index = 0; index < stations.size(); ++index) {
        const Point3& from = stations[index].at;
        const Point3& to = stations[(index + 1) % stations.size()].at;
        const Vector2 chord{.x = to.x - from.x, .y = to.y - from.y};
        const double half = length(chord) / 2.0;
        if (half >= clear) {
            return std::unexpected(SettingError::GapTooWide);
        }
        const Point2 middle{.x = (from.x + to.x) / 2.0, .y = (from.y + to.y) / 2.0};
        const Point2 seat = moved(middle, outward(unit(chord)),
                                  std::sqrt(std::max(0.0, (clear * clear) - (half * half))));
        layout.prongs.push_back({.foot = frame.place({.x = seat.x, .y = seat.y, .z = foot}),
                                 .seat = frame.place({.x = seat.x, .y = seat.y, .z = plane}),
                                 .tip = frame.place({.x = seat.x, .y = seat.y, .z = tip}),
                                 .axis = frame.z()});
        layout.rail.points.push_back(seat);
    }
    return layout;
}

}  // namespace lilivy::core
