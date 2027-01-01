// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/spacing.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <iterator>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

namespace {

/// How many halvings the search for a loop's even chord makes at most;
/// it stops sooner once the interval can narrow no more (`even_chord`).
constexpr int kHalvings = 100;

/// How far below `stone + gap`, as a share of it, a loop's even chord may
/// come and still count as it: the halving search stops within a few
/// units of the last place.
constexpr double kChordSlack = 1e-12;

/// A half: of a stone's length, and of a search's interval.
constexpr double kHalf = 0.5;

/// The fewest stones a loop takes: one has no neighbour to be spaced from.
constexpr std::size_t kFewestOnALoop = 2;

Vector3 between(const Point3& from, const Point3& to) noexcept {
    return {.x = to.x - from.x, .y = to.y - from.y, .z = to.z - from.z};
}

Point3 moved(const Point3& from, const Vector3& by, double scale) noexcept {
    return {
        .x = from.x + (by.x * scale), .y = from.y + (by.y * scale), .z = from.z + (by.z * scale)};
}

double dot(const Vector3& lhs, const Vector3& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

Vector3 reversed(const Vector3& vector) noexcept {
    return {.x = -vector.x, .y = -vector.y, .z = -vector.z};
}

double norm(const Vector3& vector) noexcept { return std::hypot(vector.x, vector.y, vector.z); }

double distance(const Point3& from, const Point3& to) noexcept { return norm(between(from, to)); }

bool finite(const Point3& point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

/// One straight piece of a path: from `from`, `length` along the unit
/// vector `along`; `start` is how far along the path it begins.
struct Segment {
    Point3 from;
    Vector3 along;
    double length;
    double start;
};

/// A polyline as the segments that have a length, and its whole length.
struct Path {
    std::vector<Segment> segments;
    double length = 0.0;
    bool closed = false;
};

Path path_of(std::span<const Point3> points, bool closed) {
    Path path{.segments = {}, .length = 0.0, .closed = closed};
    const std::size_t count = points.size();
    // Open, one piece fewer than the points: the last point joins nothing.
    std::size_t pieces = count;
    if (!closed && count > 0) {
        --pieces;
    }
    path.segments.reserve(pieces);
    for (std::size_t index = 0; index < pieces; ++index) {
        const Point3& from = points[index];
        const Vector3 step = between(from, points[(index + 1) % count]);
        const double piece = norm(step);
        if (piece <= 0.0) {
            continue;  // A repeated point.
        }
        path.segments.push_back(
            {.from = from,
             .along = {.x = step.x / piece, .y = step.y / piece, .z = step.z / piece},
             .length = piece,
             .start = path.length});
        path.length += piece;
    }
    return path;
}

/// A place on a path: `offset` along segment `segment`, and how far along
/// the path that is, counting every lap of a loop (`travelled`).
struct Place {
    std::size_t segment;
    double offset;
    double travelled;
};

Point3 point_at(const Path& path, const Place& place) noexcept {
    const Segment& segment = path.segments[place.segment];
    return moved(segment.from, segment.along, place.offset);
}

/// The first place after `from`, going along `path`, that is `chord` from
/// it as the crow flies; none if the path ends (or, a loop, comes back to
/// `from`) first. Along a straight segment the distance from a point is
/// convex, so it first reaches `chord` on the first segment whose end is
/// that far, at the further root there.
std::optional<Place> reach(const Path& path, const Place& from, double chord) {
    const Point3 origin = point_at(path, from);
    const std::size_t count = path.segments.size();
    const std::size_t last = path.closed ? from.segment + count : count;
    for (std::size_t step = from.segment; step < last; ++step) {
        const std::size_t index = step % count;
        const Segment& segment = path.segments[index];
        const Point3 end = moved(segment.from, segment.along, segment.length);
        if (distance(origin, end) < chord) {
            continue;
        }
        // |from + s · along − origin|² = chord², for the further s.
        const Vector3 lead = between(origin, segment.from);
        const double half_b = dot(lead, segment.along);
        const double rest = dot(lead, lead) - (chord * chord);
        const double root = std::sqrt(std::max(0.0, (half_b * half_b) - rest));
        const double least = step == from.segment ? from.offset : 0.0;
        const double offset = std::clamp(root - half_b, least, segment.length);
        const double forward = (segment.start + offset) -
                               (path.segments[from.segment].start + from.offset) +
                               (step >= count ? path.length : 0.0);
        return Place{.segment = index, .offset = offset, .travelled = from.travelled + forward};
    }
    return std::nullopt;
}

Station station_at(const Path& path, const Place& place) noexcept {
    return {.at = point_at(path, place), .tangent = path.segments[place.segment].along};
}

std::vector<Station> space_open(const Path& path, double stone, double gap) {
    const double half = stone * kHalf;
    std::vector<Station> stations;
    std::optional<Place> centre =
        reach(path, {.segment = 0, .offset = 0.0, .travelled = 0.0}, half);
    while (centre && reach(path, *centre, half)) {
        stations.push_back(station_at(path, *centre));
        centre = reach(path, *centre, stone + gap);
    }
    return stations;
}

/// The places of `count` centres from the loop's start, each `chord` on
/// from the one before; none if a step finds no place.
std::optional<std::vector<Place>> walk(const Path& path, std::size_t count, double chord) {
    std::vector<Place> places;
    places.reserve(count);
    places.push_back({.segment = 0, .offset = 0.0, .travelled = 0.0});
    while (places.size() < count) {
        const std::optional<Place> next = reach(path, places.back(), chord);
        if (!next) {
            return std::nullopt;
        }
        places.push_back(*next);
    }
    return places;
}

/// The chord that `count` equal steps round the loop make, the last
/// coming back to the start: the halving search for the chord whose
/// `count`-th step from the start lands a whole lap on. None once `stopped`.
std::optional<double> even_chord(const Path& path, std::size_t count,
                                 const std::function<bool()>& stopped) {
    double low = 0.0;
    double high = path.length;
    for (int halving = 0; halving < kHalvings; ++halving) {
        if (stopped()) {
            return std::nullopt;
        }
        const double middle = (low + high) * kHalf;
        if (middle <= low || middle >= high) {
            break;
        }
        const std::optional<std::vector<Place>> places = walk(path, count, middle);
        const std::optional<Place> closing =
            places ? reach(path, places->back(), middle) : std::nullopt;
        if (closing && closing->travelled < path.length) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return low;
}

std::vector<Station> space_closed(const Path& path, double stone, double gap,
                                  const std::function<bool()>& stopped) {
    const double pitch = stone + gap;
    // A chord is never longer than the line it spans: no more than this.
    const double most = std::floor(path.length / pitch);
    if (!(most >= static_cast<double>(kFewestOnALoop)) ||
        most >= static_cast<double>(std::numeric_limits<std::size_t>::max())) {
        return {};
    }
    for (auto count = static_cast<std::size_t>(most); count >= kFewestOnALoop; --count) {
        const std::optional<double> chord = even_chord(path, count, stopped);
        if (!chord) {
            return {};
        }
        if (*chord < pitch * (1.0 - kChordSlack)) {
            continue;
        }
        const std::optional<std::vector<Place>> places = walk(path, count, *chord);
        // Round a loop that bends in, the distance from the last stone can
        // pass the chord and fall back before the start: the search then
        // ends where the last step lands past it, nearer than the chord.
        if (!places || distance(point_at(path, places->back()), point_at(path, places->front())) <
                           pitch * (1.0 - kChordSlack)) {
            continue;
        }
        std::vector<Station> stations;
        stations.reserve(count);
        std::ranges::transform(*places, std::back_inserter(stations),
                               [&path](const Place& place) { return station_at(path, place); });
        return stations;
    }
    return {};
}

/// The least distance between the segments `p0`–`p1` and `q0`–`q1` (the
/// closest points of two segments, as in Ericson, *Real-Time Collision
/// Detection*, §5.1.9).
double segment_distance(const Point3& p0, const Point3& p1, const Point3& q0, const Point3& q1) {
    const Vector3 d1 = between(p0, p1);
    const Vector3 d2 = between(q0, q1);
    const Vector3 r = between(q0, p0);
    const double a = dot(d1, d1);
    const double e = dot(d2, d2);
    const double f = dot(d2, r);
    double s = 0.0;
    double t = 0.0;
    if (a <= 0.0 && e <= 0.0) {
        return distance(p0, q0);
    }
    if (a <= 0.0) {
        t = std::clamp(f / e, 0.0, 1.0);
    } else {
        const double c = dot(d1, r);
        if (e <= 0.0) {
            s = std::clamp(-c / a, 0.0, 1.0);
        } else {
            const double b = dot(d1, d2);
            const double denominator = (a * e) - (b * b);
            s = denominator > 0.0 ? std::clamp(((b * f) - (c * e)) / denominator, 0.0, 1.0) : 0.0;
            t = ((b * s) + f) / e;
            if (t < 0.0) {
                t = 0.0;
                s = std::clamp(-c / a, 0.0, 1.0);
            } else if (t > 1.0) {
                t = 1.0;
                s = std::clamp((b - c) / a, 0.0, 1.0);
            }
        }
    }
    return distance(moved(p0, d1, s), moved(q0, d2, t));
}

/// `gem`'s girdle outline in model space.
std::vector<Point3> placed_girdle(const Gem& gem) {
    const Outline outline = girdle_outline(gem);
    std::vector<Point3> placed;
    placed.reserve(outline.points.size());
    std::ranges::transform(outline.points, std::back_inserter(placed), [&gem](const Point2& point) {
        return gem.frame().place({.x = point.x, .y = point.y, .z = 0.0});
    });
    return placed;
}

}  // namespace

std::vector<Station> space_along(std::span<const Point3> points, bool closed, Millimetres stone,
                                 Millimetres gap) {
    return space_along(points, closed, stone, gap, [] { return false; });
}

std::vector<Station> space_along(std::span<const Point3> points, bool closed, Millimetres stone,
                                 Millimetres gap, const std::function<bool()>& stopped) {
    if (!std::isfinite(stone.value()) || !(stone.value() > 0.0) || !std::isfinite(gap.value()) ||
        !(gap.value() >= 0.0) || !std::ranges::all_of(points, finite)) {
        return {};
    }
    const Path path = path_of(points, closed);
    if (path.segments.empty()) {
        return {};
    }
    return closed ? space_closed(path, stone.value(), gap.value(), stopped)
                  : space_open(path, stone.value(), gap.value());
}

std::vector<Vector3> row_normals(std::span<const Footing> footings,
                                 std::span<const Station> stations, const Point3& middle,
                                 Millimetres tolerance) {
    std::vector<Vector3> normals;
    normals.reserve(footings.size());
    std::vector<std::size_t> open;  // The stones on no solid, in the row's order.
    bool turned = false;            // Whether the last of them was.
    for (std::size_t index = 0; index < footings.size(); ++index) {
        const Footing& footing = footings[index];
        if (footing.sheet) {
            if (!open.empty() && footings[open.back()].sheet != footing.sheet) {
                turned = dot(footing.normal, normals[open.back()]) < 0.0;
            }
            open.push_back(index);
        }
        normals.push_back(footing.sheet && turned ? reversed(footing.normal) : footing.normal);
    }
    if (open.empty()) {
        return normals;
    }
    const auto side_of = [&](const auto& offset) {
        const double sum =
            std::accumulate(open.begin(), open.end(), 0.0, [&](double total, std::size_t index) {
                return total + dot(offset(index), normals[index]);
            });
        return sum / static_cast<double>(open.size());
    };
    constexpr Vector3 kUp{.x = 0.0, .y = 0.0, .z = 1.0};
    for (const double side :
         {side_of([&](std::size_t index) {
              return between(footings[index].point, stations[index].at);
          }),
          side_of([&](std::size_t index) { return between(middle, stations[index].at); }),
          side_of([&kUp](std::size_t /*index*/) { return kUp; })}) {
        if (side < -tolerance.value()) {
            for (const std::size_t index : open) {
                normals[index] = reversed(normals[index]);
            }
            return normals;
        }
        if (side > tolerance.value()) {
            return normals;
        }
    }
    return normals;
}

Millimetres girdle_gap(const Gem& first, const Gem& second) {
    const std::vector<Point3> one = placed_girdle(first);
    const std::vector<Point3> other = placed_girdle(second);
    double least = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < one.size(); ++i) {
        const Point3& p0 = one[i];
        const Point3& p1 = one[(i + 1) % one.size()];
        for (std::size_t j = 0; j < other.size(); ++j) {
            least =
                std::min(least, segment_distance(p0, p1, other[j], other[(j + 1) % other.size()]));
        }
    }
    return Millimetres{least};
}

}  // namespace lilivy::core
