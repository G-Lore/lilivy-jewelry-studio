// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/pave.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <numbers>
#include <numeric>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

namespace {

constexpr double kHalf = 0.5;

/// How far a bead reaches over each girdle about it, as a share of the
/// stone: a twentieth (the project's choice; docs/settings.md).
constexpr double kBeadOverlap = 0.05;

/// How many places across a pitch, and across two rows, `pave_points`
/// tries the lattice at.
constexpr int kPhases = 16;

/// How far short of a length a measure may fall and still count as it: a
/// millionth of a millimetre, core's coincidence.
constexpr double kSlack = kCoincidence;

/// How many points round a girdle circle `circle_gap` looks for the
/// nearest place at, before it narrows down on it.
constexpr int kCircleSamples = 64;

/// How many times `circle_gap` narrows the arc it searches.
constexpr int kNarrowings = 60;

/// The share of an arc a golden-section step keeps.
constexpr double kGolden = std::numbers::phi - 1.0;

bool finite(double value) noexcept { return std::isfinite(value); }

bool within(Millimetres value, double least, double most) noexcept {
    return value.value() >= least && value.value() <= most;
}

Vector3 between(const Point3& from, const Point3& to) noexcept {
    return {.x = to.x - from.x, .y = to.y - from.y, .z = to.z - from.z};
}

double dot(const Vector3& lhs, const Vector3& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

double norm(const Vector3& vector) noexcept { return std::hypot(vector.x, vector.y, vector.z); }

double distance(const Point3& from, const Point3& to) noexcept { return norm(between(from, to)); }

/// How far `point` is from the circle of `radius` about `frame`'s origin
/// in its x and y: square to the plane, and across it from the circle.
double to_circle(const Point3& point, const Frame& frame, double radius) noexcept {
    const Vector3 offset = between(frame.origin(), point);
    const double up = dot(offset, frame.z());
    const double across = std::hypot(dot(offset, frame.x()), dot(offset, frame.y()));
    return std::hypot(up, across - radius);
}

/// The point at `angle` round the circle of `radius` about `frame`.
Point3 on_circle(const Frame& frame, double radius, double angle) noexcept {
    return frame.place({.x = radius * std::cos(angle), .y = radius * std::sin(angle), .z = 0.0});
}

/// The least distance between the circles of `radius` about `first` and
/// `second`: the nearest of points round the first, then narrowed down on
/// by golden section within a sample's step either side of it.
double circle_gap(const Frame& first, const Frame& second, double radius) noexcept {
    const auto gap_at = [&](double angle) {
        return to_circle(on_circle(first, radius, angle), second, radius);
    };
    const double step = 2.0 * std::numbers::pi / static_cast<double>(kCircleSamples);
    double best_angle = 0.0;
    double best = std::numeric_limits<double>::infinity();
    for (int sample = 0; sample < kCircleSamples; ++sample) {
        const double angle = step * static_cast<double>(sample);
        if (const double gap = gap_at(angle); gap < best) {
            best = gap;
            best_angle = angle;
        }
    }
    double low = best_angle - step;
    double high = best_angle + step;
    for (int narrowing = 0; narrowing < kNarrowings; ++narrowing) {
        const double left = high - (kGolden * (high - low));
        const double right = low + (kGolden * (high - low));
        if (gap_at(left) < gap_at(right)) {
            high = right;
        } else {
            low = left;
        }
    }
    return std::min(best, gap_at((low + high) * kHalf));
}

double distance(const Point2& from, const Point2& to) noexcept {
    return std::hypot(to.x - from.x, to.y - from.y);
}

/// How far `point` is from the segment `from`–`to`.
double to_segment(const Point2& point, const Point2& from, const Point2& to) noexcept {
    const double dx = to.x - from.x;
    const double dy = to.y - from.y;
    const double squared = (dx * dx) + (dy * dy);
    const double share =
        squared > 0.0
            ? std::clamp((((point.x - from.x) * dx) + ((point.y - from.y) * dy)) / squared, 0.0,
                         1.0)
            : 0.0;
    return distance(point, {.x = from.x + (share * dx), .y = from.y + (share * dy)});
}

/// Whether `point` is inside the polygon `points` (even-odd crossings).
bool inside(const std::vector<Point2>& points, const Point2& point) noexcept {
    bool in = false;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Point2& a = points[index];
        const Point2& b = points[(index + points.size() - 1) % points.size()];
        if ((a.y > point.y) != (b.y > point.y) &&
            point.x < a.x + ((b.x - a.x) * (point.y - a.y) / (b.y - a.y))) {
            in = !in;
        }
    }
    return in;
}

/// How far `point` is from the nearest side of the polygon `points`.
double to_outline(const std::vector<Point2>& points, const Point2& point) noexcept {
    double nearest = std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index < points.size(); ++index) {
        nearest = std::min(nearest,
                           to_segment(point, points[index], points[(index + 1) % points.size()]));
    }
    return nearest;
}

/// A box in the plane.
struct Box2 {
    double min_x;
    double min_y;
    double max_x;
    double max_y;
};

Box2 bounds_of(const std::vector<Point2>& points) noexcept {
    Box2 box{.min_x = std::numeric_limits<double>::infinity(),
             .min_y = std::numeric_limits<double>::infinity(),
             .max_x = -std::numeric_limits<double>::infinity(),
             .max_y = -std::numeric_limits<double>::infinity()};
    for (const Point2& point : points) {
        box.min_x = std::min(box.min_x, point.x);
        box.min_y = std::min(box.min_y, point.y);
        box.max_x = std::max(box.max_x, point.x);
        box.max_y = std::max(box.max_y, point.y);
    }
    return box;
}

/// The lattice's places that the region takes, its first row's first
/// place at (`x0`, `y0`): rows `row` apart, places `pitch` apart along
/// each, every other row moved along by half a pitch.
std::vector<Point2> lattice_in(const std::vector<Point2>& region, const Box2& inner, double inset,
                               double pitch, double row, double x0, double y0) {
    std::vector<Point2> placed;
    // The inner box, a hair wider: a place just outside it by rounding may
    // still keep the inset within the slack.
    const auto first_row = static_cast<std::int64_t>(std::ceil((inner.min_y - kSlack - y0) / row));
    const auto last_row = static_cast<std::int64_t>(std::floor((inner.max_y + kSlack - y0) / row));
    for (std::int64_t r = first_row; r <= last_row; ++r) {
        const double y = y0 + (static_cast<double>(r) * row);
        const double shift = ((r % 2) + 2) % 2 == 1 ? pitch * kHalf : 0.0;
        const auto first =
            static_cast<std::int64_t>(std::ceil((inner.min_x - kSlack - x0 - shift) / pitch));
        const auto last =
            static_cast<std::int64_t>(std::floor((inner.max_x + kSlack - x0 - shift) / pitch));
        for (std::int64_t k = first; k <= last; ++k) {
            const Point2 point{.x = x0 + shift + (static_cast<double>(k) * pitch), .y = y};
            if (inside(region, point) && to_outline(region, point) >= inset - kSlack) {
                placed.push_back(point);
            }
        }
    }
    return placed;
}

/// How far the mean of `points` is from `centre`.
double off_centre(const std::vector<Point2>& points, const Point2& centre) noexcept {
    Point2 sum{.x = 0.0, .y = 0.0};
    for (const Point2& point : points) {
        sum.x += point.x;
        sum.y += point.y;
    }
    const auto count = static_cast<double>(points.size());
    return distance({.x = sum.x / count, .y = sum.y / count}, centre);
}

/// How high `stone`'s top stands above its girdle's centre: its highest
/// facet's point, or a cabochon's dome.
double top_of(const Gem& stone) {
    const auto at_origin =
        Gem::make(stone.cut(), stone.size(), stone.material(), Frame::world(), stone.proportions());
    if (!at_origin) {
        return 0.0;  // The same stone, moved: `make` took it once.
    }
    if (const std::optional<Dome> cap = dome(*at_origin)) {
        return cap->height;
    }
    const Polyhedron faceted = facets(*at_origin);
    return std::accumulate(faceted.positions.begin(), faceted.positions.end(), 0.0,
                           [](double top, const Point3& point) { return std::max(top, point.z); });
}

/// Two stones by their places among the stones given.
struct Edge {
    std::size_t first;
    std::size_t second;
    /// How many three-stone triangles it is a side of.
    int triangles = 0;
    /// The third stone of the last such triangle.
    std::size_t third = 0;
};

/// A third, as a centroid takes of three points.
constexpr double kThird = 1.0 / 3.0;

/// The pairs of `stones` no further than `reach` apart, each once, the
/// lower index first, in order.
std::vector<Edge> neighbour_edges(std::span<const Point2> stones, double reach) {
    std::vector<Edge> edges;
    for (std::size_t first = 0; first < stones.size(); ++first) {
        for (std::size_t second = first + 1; second < stones.size(); ++second) {
            if (distance(stones[first], stones[second]) <= reach) {
                edges.push_back({.first = first, .second = second});
            }
        }
    }
    return edges;
}

/// A bead at the centroid of each three of `stones` that are all
/// neighbours (no further than `reach` apart), in the order of their
/// stones; each such triangle counted on its sides among `edges`.
std::vector<Point2> centroid_beads(std::span<const Point2> stones, std::vector<Edge>& edges,
                                   double reach) {
    const auto neighbours = [&](std::size_t a, std::size_t b) {
        return distance(stones[a], stones[b]) <= reach;
    };
    std::vector<Point2> beads;
    // By index: the triangles found are counted on the edges themselves.
    const std::size_t pairs = edges.size();
    for (std::size_t index = 0; index < pairs; ++index) {
        const std::size_t first = edges[index].first;
        const std::size_t second = edges[index].second;
        for (std::size_t third = second + 1; third < stones.size(); ++third) {
            if (!neighbours(first, third) || !neighbours(second, third)) {
                continue;
            }
            const Point2& a = stones[first];
            const Point2& b = stones[second];
            const Point2& c = stones[third];
            beads.push_back({.x = (a.x + b.x + c.x) * kThird, .y = (a.y + b.y + c.y) * kThird});
            // Every side of the triangle is one of the edges, found from
            // its first two stones.
            for (const std::array<std::size_t, 3> side :
                 {std::array{first, second, third}, std::array{first, third, second},
                  std::array{second, third, first}}) {
                const auto found = std::ranges::find_if(edges, [&side](const Edge& each) {
                    return each.first == side[0] && each.second == side[1];
                });
                if (found != edges.end()) {
                    ++found->triangles;
                    found->third = side[2];
                }
            }
        }
    }
    return beads;
}

/// A bead on each open side of each of `edges` between
/// `stones` a `pitch` apart that is a side of fewer than two triangles:
/// where the centroid of a triangle on that side would be, out from the
/// edge's middle by a third of the triangle's height, the left side
/// (counter-clockwise from the first stone to the second) first.
std::vector<Point2> edge_beads(std::span<const Point2> stones, std::span<const Edge> edges,
                               double pitch) {
    std::vector<Point2> beads;
    const double out = pitch * std::numbers::sqrt3 * kHalf * kThird;
    for (const Edge& edge : edges) {
        if (edge.triangles >= 2) {
            continue;
        }
        const Point2& a = stones[edge.first];
        const Point2& b = stones[edge.second];
        const double apart = distance(a, b);
        if (!(apart > 0.0)) {
            continue;
        }
        const Point2 middle{.x = (a.x + b.x) * kHalf, .y = (a.y + b.y) * kHalf};
        // Left of the way from the first stone to the second.
        const Point2 left{.x = -(b.y - a.y) / apart, .y = (b.x - a.x) / apart};
        // How far the triangle's own third stone lies to the left: its side
        // already has a bead, at the triangle's centroid.
        const double toward = edge.triangles == 1 ? ((stones[edge.third].x - middle.x) * left.x) +
                                                        ((stones[edge.third].y - middle.y) * left.y)
                                                  : 0.0;
        for (const double side : {1.0, -1.0}) {
            if (toward * side > 0.0) {
                continue;
            }
            beads.push_back(
                {.x = middle.x + (side * out * left.x), .y = middle.y + (side * out * left.y)});
        }
    }
    return beads;
}
}  // namespace

std::expected<PaveSpec, SettingError> PaveSpec::make(const PaveValues& values) noexcept {
    for (const Millimetres each :
         {values.stone, values.gap, values.margin, values.bead, values.depth}) {
        if (!finite(each.value())) {
            return std::unexpected{SettingError::NotFinite};
        }
    }
    if (!within(values.stone, kStoneMinimum, kCircleMaximum) ||
        !within(values.gap, 0.0, kGapMaximum) || !within(values.margin, 0.0, kMarginMaximum) ||
        !within(values.bead, kBeadMinimum, kBeadMaximum) ||
        !within(values.depth, 0.0, kDepthMaximum)) {
        return std::unexpected{SettingError::OutOfRange};
    }
    return PaveSpec{values};
}

std::expected<PaveSpec, SettingError> PaveSpec::standard(const Gem& stone, Millimetres gap) {
    // The size typed, not the circle: a round's girdle facets stand a
    // hair outside its diameter (`girdle_outline`).
    if (!within(stone.size().length(), kStoneMinimum, kStoneMaximum)) {
        return std::unexpected{SettingError::OutOfRange};
    }
    const Outline girdle = girdle_outline(stone);
    const double reach = std::accumulate(
        girdle.points.begin(), girdle.points.end(), 0.0, [](double furthest, const Point2& point) {
            return std::max(furthest, std::hypot(point.x, point.y));
        });
    const double diameter = 2.0 * reach;
    // Three stones a pitch apart leave their centroid a pitch over √3 from
    // each: the bead reaches from there over every girdle by the overlap.
    const double spacing = diameter + gap.value();
    const double room = (spacing / std::numbers::sqrt3) - reach;
    const double bead =
        std::clamp(2.0 * (room + (kBeadOverlap * diameter)), kBeadMinimum, kBeadMaximum);
    return make({.stone = Millimetres{diameter},
                 .gap = gap,
                 .margin = gap,
                 .bead = Millimetres{finite(bead) ? bead : kBeadMinimum},
                 .depth = Millimetres{std::min(top_of(stone), kDepthMaximum)}});
}

std::vector<Point2> pave_points(const Outline& region, const PaveSpec& spec) {
    constexpr std::size_t kLeast = 3;
    const std::vector<Point2>& points = region.points;
    if (points.size() < kLeast || !std::ranges::all_of(points, [](const Point2& point) {
            return finite(point.x) && finite(point.y);
        })) {
        return {};
    }
    const PaveValues& values = spec.values();
    const double pitch = spec.pitch().value();
    const double row = pitch * std::numbers::sqrt3 * kHalf;
    const double inset = values.margin.value() + (values.stone.value() * kHalf);
    const Box2 outer = bounds_of(points);
    const Box2 inner{.min_x = outer.min_x + inset,
                     .min_y = outer.min_y + inset,
                     .max_x = outer.max_x - inset,
                     .max_y = outer.max_y - inset};
    if (inner.min_x > inner.max_x + kSlack || inner.min_y > inner.max_y + kSlack) {
        return {};
    }
    const Point2 middle{.x = (inner.min_x + inner.max_x) * kHalf,
                        .y = (inner.min_y + inner.max_y) * kHalf};
    std::vector<Point2> best;
    double best_off = std::numeric_limits<double>::infinity();
    for (int j = 0; j < kPhases; ++j) {
        // A lattice repeats every pitch along a row, and every two rows.
        // The first place a hair below and left of the region's own, so
        // that a row that just fits is not lost to rounding.
        const double y0 =
            inner.min_y - (kSlack * kHalf) + (2.0 * row * static_cast<double>(j) / double{kPhases});
        for (int i = 0; i < kPhases; ++i) {
            const double x0 =
                inner.min_x - (kSlack * kHalf) + (pitch * static_cast<double>(i) / double{kPhases});
            std::vector<Point2> placed = lattice_in(points, inner, inset, pitch, row, x0, y0);
            if (placed.empty() || placed.size() < best.size()) {
                continue;
            }
            const double off = off_centre(placed, middle);
            if (placed.size() > best.size() || off < best_off) {
                best = std::move(placed);
                best_off = off;
            }
        }
    }
    return best;
}

Millimetres least_gap(std::span<const Frame> frames, Millimetres stone) {
    const double radius = stone.value() * kHalf;
    double least = std::numeric_limits<double>::infinity();
    for (std::size_t first = 0; first < frames.size(); ++first) {
        for (std::size_t second = first + 1; second < frames.size(); ++second) {
            // No two points of the girdles are nearer than their centres
            // less a stone.
            const double apart = distance(frames[first].origin(), frames[second].origin());
            if (apart - stone.value() >= least) {
                continue;
            }
            least = std::min(least, circle_gap(frames[first], frames[second], radius));
        }
    }
    return Millimetres{least};
}

std::vector<std::size_t> drop_crowded(std::span<const Frame> frames, Millimetres stone,
                                      Millimetres gap) {
    if (!finite(stone.value()) || !(stone.value() > 0.0) || !finite(gap.value()) ||
        !(gap.value() >= 0.0)) {
        return {};
    }
    const double radius = stone.value() * kHalf;
    const double clear = stone.value() + gap.value();
    std::vector<std::size_t> kept;
    for (std::size_t index = 0; index < frames.size(); ++index) {
        const Frame& candidate = frames[index];
        const bool crowded = std::ranges::any_of(kept, [&](std::size_t other) {
            const double apart = distance(candidate.origin(), frames[other].origin());
            if (apart >= clear) {
                return false;
            }
            if (apart < stone.value()) {
                return true;
            }
            return circle_gap(candidate, frames[other], radius) < gap.value() - kSlack;
        });
        if (!crowded) {
            kept.push_back(index);
        }
    }
    return kept;
}

std::vector<Point2> bead_points(std::span<const Point2> stones, const PaveSpec& spec) {
    const double pitch = spec.pitch().value();
    const double reach = pitch * (1.0 + kSlack);
    std::vector<Edge> edges = neighbour_edges(stones, reach);
    std::vector<Point2> beads = centroid_beads(stones, edges, reach);
    std::ranges::copy(edge_beads(stones, edges, pitch), std::back_inserter(beads));
    return beads;
}
}  // namespace lilivy::core
