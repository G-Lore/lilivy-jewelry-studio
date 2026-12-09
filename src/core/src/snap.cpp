// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/snap.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "clip.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/wireframe.hpp"

namespace lilivy::core {
namespace {

using detail::Clip;
using detail::Pixel;

/// Below this, a ray counts as running along a plane.
constexpr double kParallel = 1e-12;

/// Snaps closer to the nearest than this, in pixels, are a tie.
constexpr float kTie = 1.0F;

double dot(const Vector3& lhs, const Vector3& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

Vector3 cross(const Vector3& lhs, const Vector3& rhs) noexcept {
    return {.x = (lhs.y * rhs.z) - (lhs.z * rhs.y),
            .y = (lhs.z * rhs.x) - (lhs.x * rhs.z),
            .z = (lhs.x * rhs.y) - (lhs.y * rhs.x)};
}

/// `vector` scaled to unit length; a zero vector stays zero.
Vector3 unit(const Vector3& vector) noexcept {
    const double norm = std::sqrt(dot(vector, vector));
    if (!(norm > 0.0)) {
        return {.x = 0.0, .y = 0.0, .z = 0.0};
    }
    return {.x = vector.x / norm, .y = vector.y / norm, .z = vector.z / norm};
}

Vector3 between(const Point3& from, const Point3& to) noexcept {
    return {.x = to.x - from.x, .y = to.y - from.y, .z = to.z - from.z};
}

Point3 offset(const Point3& point, const Vector3& along, double distance) noexcept {
    return {.x = point.x + (along.x * distance),
            .y = point.y + (along.y * distance),
            .z = point.z + (along.z * distance)};
}

/// A construction plane's axes, each of unit length: `x` and `y` in the
/// plane, `y` square to `x` (the normal crossed with it), and the normal.
struct Frame {
    Vector3 x;
    Vector3 y;
    Vector3 normal;
};

Frame frame_of(const ConstructionPlane& plane) noexcept {
    return {.x = unit(plane.x_axis),
            .y = unit(cross(plane.normal, plane.x_axis)),
            .normal = unit(plane.normal)};
}

/// How far below a half, in steps, still counts as the half: 0.15 / 0.1
/// is 1.4999999999999998 in binary, and is meant as halfway.
constexpr double kHalfwaySlack = 1e-9;

/// `coordinate` rounded to the nearest multiple of `spacing`, halfway
/// (within `kHalfwaySlack` of a step) away from zero.
double round_to(double coordinate, double spacing) noexcept {
    const double steps = coordinate / spacing;
    return std::round(steps + std::copysign(kHalfwaySlack, steps)) * spacing;
}

/// How many grid lines lie on either side of an axis, each way.
constexpr int kGridLinesEachSide = 100;
static_assert(kGridLinesEachSide * kGridMinorSpacing == kGridHalfSize);

/// The kind of a grid line `index` lines from an axis, either side, other
/// than the axis itself.
GridLineKind grid_kind(int index) noexcept {
    return index % kGridMajorEvery == 0 ? GridLineKind::Major : GridLineKind::Minor;
}

/// The kinds in the order they win a tie.
constexpr std::array<SnapKind, kSnapKindCount> kPriority{SnapKind::End,    SnapKind::Point,
                                                         SnapKind::Centre, SnapKind::Quad,
                                                         SnapKind::Mid,    SnapKind::Near};

/// How a kind ranks in a tie: lower wins.
std::ptrdiff_t rank(SnapKind kind) noexcept {
    return std::ranges::find(kPriority, kind) - kPriority.begin();
}

/// Whether `pixel` is in the view, where what it shows is drawn.
bool in_view(Pixel pixel, const SnapQuery& query) noexcept {
    return pixel.x >= 0.0F && pixel.x <= query.width && pixel.y >= 0.0F && pixel.y <= query.height;
}

/// A snap found, with its distance from the cursor on the screen.
struct Found {
    Snap snap;
    float distance;
};

/// The point of the drawn part of the segment from `from` to `to` nearest
/// the cursor on the screen, with its distance in pixels; none if nothing
/// of the segment is drawn.
std::optional<Found> nearest_on(const Point3& from, const Point3& to, const SnapQuery& query,
                                Pixel cursor) noexcept {
    const Clip clip_from = detail::to_clip(query.view_projection, from);
    const Clip clip_to = detail::to_clip(query.view_projection, to);
    const float from_beyond = detail::beyond_near(clip_from);
    const float to_beyond = detail::beyond_near(clip_to);
    // Not `<`: a NaN leaves the segment out too.
    if (!(from_beyond >= 0.0F) && !(to_beyond >= 0.0F)) {
        return std::nullopt;
    }
    // The drawn part runs from `start` to `end` of the way along, in model
    // space and in clip space alike: the near plane cuts it there.
    float start = 0.0F;
    float end = 1.0F;
    if (!(from_beyond >= 0.0F)) {
        start = from_beyond / (from_beyond - to_beyond);
    } else if (!(to_beyond >= 0.0F)) {
        end = from_beyond / (from_beyond - to_beyond);
    }
    const Clip near_end = detail::lerp(clip_from, clip_to, start);
    const Clip far_end = detail::lerp(clip_from, clip_to, end);
    const std::optional<Pixel> first = detail::to_pixel(near_end, query.width, query.height);
    const std::optional<Pixel> last = detail::to_pixel(far_end, query.width, query.height);
    if (!first || !last) {
        return std::nullopt;
    }
    const float dx = last->x - first->x;
    const float dy = last->y - first->y;
    const float squared = (dx * dx) + (dy * dy);
    float on_screen = 0.0F;
    if (squared > 0.0F) {
        on_screen = std::clamp(
            (((cursor.x - first->x) * dx) + ((cursor.y - first->y) * dy)) / squared, 0.0F, 1.0F);
    }
    const Pixel nearest{.x = first->x + (on_screen * dx), .y = first->y + (on_screen * dy)};
    if (!in_view(nearest, query)) {
        return std::nullopt;
    }
    const float distance = std::hypot(cursor.x - nearest.x, cursor.y - nearest.y);
    // A step along the screen is not the same step in depth: under
    // perspective, `on_screen` of the way across the screen is `in_clip` of
    // the way in clip space, weighted by the ends' w.
    const float weighted_near = on_screen * near_end.w;
    const float weight = weighted_near + ((1.0F - on_screen) * far_end.w);
    const float in_clip = weight > 0.0F ? weighted_near / weight : on_screen;
    const auto along = static_cast<double>(start + (in_clip * (end - start)));
    return Found{.snap = {.point = {.x = from.x + (along * (to.x - from.x)),
                                    .y = from.y + (along * (to.y - from.y)),
                                    .z = from.z + (along * (to.z - from.z))},
                          .kind = SnapKind::Near},
                 .distance = distance};
}

/// `candidate` with its distance from the cursor on the screen; none if
/// it is not drawn.
std::optional<Found> measured(const SnapCandidate& candidate, const SnapQuery& query,
                              Pixel cursor) noexcept {
    const Clip clip = detail::to_clip(query.view_projection, candidate.point);
    if (!(detail::beyond_near(clip) >= 0.0F)) {
        return std::nullopt;
    }
    const std::optional<Pixel> pixel = detail::to_pixel(clip, query.width, query.height);
    if (!pixel || !in_view(*pixel, query)) {
        return std::nullopt;
    }
    return Found{.snap = {.point = candidate.point, .kind = candidate.kind},
                 .distance = std::hypot(pixel->x - cursor.x, pixel->y - cursor.y)};
}

}  // namespace

ConstructionPlane plane_for(StandardView view) noexcept {
    constexpr Point3 kOrigin{.x = 0.0, .y = 0.0, .z = 0.0};
    switch (view) {
        case StandardView::Top:
        case StandardView::Perspective:
            return {.origin = kOrigin,
                    .normal = {.x = 0.0, .y = 0.0, .z = 1.0},
                    .x_axis = {.x = 1.0, .y = 0.0, .z = 0.0}};
        case StandardView::Front:
            return {.origin = kOrigin,
                    .normal = {.x = 0.0, .y = -1.0, .z = 0.0},
                    .x_axis = {.x = 1.0, .y = 0.0, .z = 0.0}};
        case StandardView::Right:
            return {.origin = kOrigin,
                    .normal = {.x = 1.0, .y = 0.0, .z = 0.0},
                    .x_axis = {.x = 0.0, .y = 1.0, .z = 0.0}};
    }
    std::unreachable();
}

std::optional<Point3> intersect(const Ray& ray, const ConstructionPlane& plane) noexcept {
    const Vector3 direction{.x = static_cast<double>(ray.direction.x),
                            .y = static_cast<double>(ray.direction.y),
                            .z = static_cast<double>(ray.direction.z)};
    const Vector3 to_plane{.x = plane.origin.x - static_cast<double>(ray.origin.x),
                           .y = plane.origin.y - static_cast<double>(ray.origin.y),
                           .z = plane.origin.z - static_cast<double>(ray.origin.z)};
    const double slant = dot(plane.normal, direction);
    if (!(std::abs(slant) >= kParallel)) {
        return std::nullopt;
    }
    const double along = dot(plane.normal, to_plane) / slant;
    if (!(along >= 0.0)) {
        return std::nullopt;
    }
    return Point3{.x = static_cast<double>(ray.origin.x) + (along * direction.x),
                  .y = static_cast<double>(ray.origin.y) + (along * direction.y),
                  .z = static_cast<double>(ray.origin.z) + (along * direction.z)};
}

double grid_step_length(GridStep step) noexcept {
    constexpr double kTenth = 0.1;
    constexpr double kQuarter = 0.25;
    constexpr double kHalf = 0.5;
    constexpr double kOne = 1.0;
    switch (step) {
        case GridStep::Tenth:
            return kTenth;
        case GridStep::Quarter:
            return kQuarter;
        case GridStep::Half:
            return kHalf;
        case GridStep::One:
            return kOne;
    }
    std::unreachable();
}

Point3 snap_to_grid(const Point3& p, const ConstructionPlane& plane, GridStep step) noexcept {
    const Frame frame = frame_of(plane);
    const Vector3 from_origin = between(plane.origin, p);
    const double spacing = grid_step_length(step);
    const double along_x = round_to(dot(from_origin, frame.x), spacing);
    const double along_y = round_to(dot(from_origin, frame.y), spacing);
    const double off_plane = dot(from_origin, frame.normal);
    return offset(offset(offset(plane.origin, frame.x, along_x), frame.y, along_y), frame.normal,
                  off_plane);
}

Point3 ortho(const Point3& from, const Point3& to, const ConstructionPlane& plane) noexcept {
    const Frame frame = frame_of(plane);
    const Vector3 move = between(from, to);
    const double along_x = dot(move, frame.x);
    const double along_y = dot(move, frame.y);
    // In the plane, the line along x is |along_y| from `to` and the line
    // along y |along_x|: the nearer is the one the move runs more along.
    if (std::abs(along_x) >= std::abs(along_y)) {
        return offset(from, frame.x, along_x);
    }
    return offset(from, frame.y, along_y);
}

std::vector<GridLine> grid_lines(const ConstructionPlane& plane) {
    const Frame frame = frame_of(plane);
    constexpr std::size_t kLinesEachWay = (2 * kGridLinesEachSide) + 1;
    std::vector<GridLine> lines;
    lines.reserve(2 * kLinesEachWay);
    // The line `index` lines from the origin along `across`, running along
    // `along` from edge to edge of the square.
    const auto line = [&plane](const Vector3& along, const Vector3& across, int index,
                               GridLineKind kind) {
        const Point3 middle =
            offset(plane.origin, across, static_cast<double>(index) * kGridMinorSpacing);
        return GridLine{.from = offset(middle, along, -kGridHalfSize),
                        .to = offset(middle, along, kGridHalfSize),
                        .kind = kind};
    };
    for (const GridLineKind kind : {GridLineKind::Minor, GridLineKind::Major}) {
        for (int index = -kGridLinesEachSide; index <= kGridLinesEachSide; ++index) {
            if (index != 0 && grid_kind(index) == kind) {
                lines.push_back(line(frame.x, frame.y, index, kind));
                lines.push_back(line(frame.y, frame.x, index, kind));
            }
        }
    }
    lines.push_back(line(frame.x, frame.y, 0, GridLineKind::XAxis));
    lines.push_back(line(frame.y, frame.x, 0, GridLineKind::YAxis));
    return lines;
}

std::optional<Snap> find_snap(std::span<const SnapSource> sources, const SnapQuery& query) {
    const Pixel cursor{.x = query.x, .y = query.y};
    std::vector<Found> found_all;
    const auto consider = [&](const Found& found) {
        // Not `>`: a NaN distance is no snap either.
        if (found.distance <= query.radius) {
            found_all.push_back(found);
        }
    };
    for (const SnapSource& source : sources) {
        for (const SnapCandidate& candidate : source.candidates) {
            if (!query.enabled.contains(candidate.kind)) {
                continue;
            }
            if (const auto found = measured(candidate, query, cursor)) {
                consider(*found);
            }
        }
        if (!query.enabled.contains(SnapKind::Near)) {
            continue;
        }
        for (const Polyline& line : source.lines) {
            for (std::size_t index = 1; index < line.points.size(); ++index) {
                // 1 <= index < size(): both reads are in range.
                if (const auto found =
                        nearest_on(line.points[index - 1], line.points[index], query, cursor)) {
                    consider(*found);
                }
            }
        }
    }
    if (found_all.empty()) {
        return std::nullopt;
    }
    const float nearest = std::ranges::min(found_all, {}, &Found::distance).distance;
    std::erase_if(found_all,
                  [nearest](const Found& found) { return found.distance > nearest + kTie; });
    // Of the ties, the kind ranked first; of that kind, the nearest.
    return std::ranges::min(
               found_all, {},
               [](const Found& found) { return std::pair{rank(found.snap.kind), found.distance}; })
        .snap;
}

}  // namespace lilivy::core
