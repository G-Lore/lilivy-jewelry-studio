// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/facets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"

namespace lilivy::core {

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kHalfTurnDegrees = 180.0;
constexpr std::size_t kGirdleFacets = 64;
/// Bezels, stars and mains: a brilliant's eight-fold symmetry.
constexpr std::size_t kSymmetry = 8;
constexpr double kCaratsPerGram = 5.0;
constexpr double kCubicMillimetresPerCubicCentimetre = 1000.0;
/// How far from a plane, against the gem's diameter, a point still lies on
/// it while clipping. Far below `kCoincidence`, so that a point counted on
/// a plane stays on it to the tests' planarity bound, and far above the
/// rounding of the arithmetic that put it there.
constexpr double kOnPlane = 1e-11;
/// How far the box clipping starts from reaches past the stone, in radii.
constexpr double kBoxReach = 2.0;
/// A triangle and the origin span a tetrahedron of a sixth of their triple product.
constexpr double kTetrahedronPerTripleProduct = 6.0;

/// The half-space n · p ≤ offset, `normal` of unit length, pointing out.
struct Plane {
    Vector3 normal;
    double offset;
};

using Polygon = std::vector<Point3>;

Vector3 between(const Point3& from, const Point3& to) noexcept {
    return {.x = to.x - from.x, .y = to.y - from.y, .z = to.z - from.z};
}

double dot(const Vector3& lhs, const Vector3& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

double dot(const Vector3& lhs, const Point3& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

Vector3 cross(const Vector3& lhs, const Vector3& rhs) noexcept {
    return {.x = (lhs.y * rhs.z) - (lhs.z * rhs.y),
            .y = (lhs.z * rhs.x) - (lhs.x * rhs.z),
            .z = (lhs.x * rhs.y) - (lhs.y * rhs.x)};
}

Vector3 unit(const Vector3& vector) noexcept {
    const double norm = std::hypot(vector.x, vector.y, vector.z);
    return {.x = vector.x / norm, .y = vector.y / norm, .z = vector.z / norm};
}

double distance(const Point3& lhs, const Point3& rhs) noexcept {
    return std::hypot(lhs.x - rhs.x, lhs.y - rhs.y, lhs.z - rhs.z);
}

double radians(double degrees) noexcept { return degrees * kPi / kHalfTurnDegrees; }

/// The point `radius` from the axis at `azimuth` (radians from x toward y),
/// at height `z`.
Point3 polar(double radius, double azimuth, double z) noexcept {
    return {.x = radius * std::cos(azimuth), .y = radius * std::sin(azimuth), .z = z};
}

/// The plane through `point` with the outward unit `normal`.
Plane plane_at(const Vector3& normal, const Point3& point) noexcept {
    return {.normal = normal, .offset = dot(normal, point)};
}

/// The plane through three points, facing away from `inside`, a point
/// the stone holds inside.
Plane plane_through(const Point3& first, const Point3& second, const Point3& third,
                    const Point3& inside) noexcept {
    Vector3 normal = unit(cross(between(first, second), between(first, third)));
    if (dot(normal, between(inside, first)) < 0.0) {
        normal = {.x = -normal.x, .y = -normal.y, .z = -normal.z};
    }
    return plane_at(normal, first);
}

/// The plane through three points, facing away from the local origin,
/// which every whole gem holds inside.
Plane plane_through(const Point3& first, const Point3& second, const Point3& third) noexcept {
    return plane_through(first, second, third, Point3{.x = 0.0, .y = 0.0, .z = 0.0});
}

/// A box, its faces counter-clockwise seen from outside.
std::vector<Polygon> box(double half, double bottom, double top) {
    const Point3 p000{.x = -half, .y = -half, .z = bottom};
    const Point3 p100{.x = half, .y = -half, .z = bottom};
    const Point3 p110{.x = half, .y = half, .z = bottom};
    const Point3 p010{.x = -half, .y = half, .z = bottom};
    const Point3 p001{.x = -half, .y = -half, .z = top};
    const Point3 p101{.x = half, .y = -half, .z = top};
    const Point3 p111{.x = half, .y = half, .z = top};
    const Point3 p011{.x = -half, .y = half, .z = top};
    return {
        {p000, p010, p110, p100},  // bottom, -z
        {p001, p101, p111, p011},  // top, +z
        {p000, p100, p101, p001},  // front, -y
        {p010, p011, p111, p110},  // back, +y
        {p000, p001, p011, p010},  // left, -x
        {p100, p110, p111, p101},  // right, +x
    };
}

/// How many times as far apart as a point may be from a plane and lie on it
/// two roundings of one point may be.
constexpr double kOnePoint = 10.0;

/// `points` less any closer than `apart` to one kept before it.
Polygon distinct(const Polygon& points, double apart) {
    Polygon kept;
    std::ranges::copy_if(points, std::back_inserter(kept), [&kept, apart](const Point3& point) {
        return std::ranges::none_of(
            kept, [&point, apart](const Point3& each) { return distance(each, point) < apart; });
    });
    return kept;
}

/// `points`, all on `plane` and on a convex polygon's boundary, in order
/// counter-clockwise seen from outside (from the side `plane.normal`
/// points to).
Polygon ordered(const Polygon& points, const Plane& plane) {
    Point3 centre{.x = 0.0, .y = 0.0, .z = 0.0};
    for (const Point3& point : points) {
        centre.x += point.x;
        centre.y += point.y;
        centre.z += point.z;
    }
    const auto count = static_cast<double>(points.size());
    centre = {.x = centre.x / count, .y = centre.y / count, .z = centre.z / count};
    // u across the normal, along the axis the normal leans on least; v = n × u,
    // so that the angle from u toward v turns counter-clockwise about n.
    const Vector3& normal = plane.normal;
    const double ax = std::abs(normal.x);
    const double ay = std::abs(normal.y);
    const double az = std::abs(normal.z);
    Vector3 axis{.x = 0.0, .y = 0.0, .z = 1.0};
    if (ax <= ay && ax <= az) {
        axis = {.x = 1.0, .y = 0.0, .z = 0.0};
    } else if (ay <= az) {
        axis = {.x = 0.0, .y = 1.0, .z = 0.0};
    }
    const Vector3 u = unit(cross(normal, axis));
    const Vector3 v = cross(normal, u);
    std::vector<std::pair<double, Point3>> keyed;
    keyed.reserve(points.size());
    for (const Point3& point : points) {
        const Vector3 offset = between(centre, point);
        keyed.emplace_back(std::atan2(dot(v, offset), dot(u, offset)), point);
    }
    std::ranges::sort(keyed, {}, &std::pair<double, Point3>::first);
    Polygon result;
    result.reserve(keyed.size());
    for (const auto& [angle, point] : keyed) {
        result.push_back(point);
    }
    return result;
}

/// `faces`, a convex polyhedron's, less what lies outside `plane`, closed
/// again by a face on the plane. A plane that cuts nothing leaves them as
/// they are. `on_plane` is how far from the plane a point still lies on it.
void clip(std::vector<Polygon>& faces, const Plane& plane, double on_plane) {
    const auto side = [&plane](const Point3& point) {
        return dot(plane.normal, point) - plane.offset;
    };
    const bool cuts = std::ranges::any_of(faces, [&](const Polygon& face) {
        return std::ranges::any_of(face,
                                   [&](const Point3& point) { return side(point) > on_plane; });
    });
    if (!cuts) {
        return;
    }
    std::vector<Polygon> kept;
    Polygon cap;
    for (const Polygon& face : faces) {
        Polygon inside;
        for (std::size_t index = 0; index < face.size(); ++index) {
            const Point3& from = face.at(index);
            const Point3& to = face.at((index + 1) % face.size());
            const double from_side = side(from);
            const double to_side = side(to);
            if (from_side <= on_plane) {
                inside.push_back(from);
                if (from_side >= -on_plane) {
                    cap.push_back(from);
                }
            }
            if ((from_side < -on_plane && to_side > on_plane) ||
                (from_side > on_plane && to_side < -on_plane)) {
                const double along = from_side / (from_side - to_side);
                const Point3 crossing{.x = from.x + (along * (to.x - from.x)),
                                      .y = from.y + (along * (to.y - from.y)),
                                      .z = from.z + (along * (to.z - from.z))};
                inside.push_back(crossing);
                cap.push_back(crossing);
            }
        }
        if (inside.size() >= 3) {
            kept.push_back(std::move(inside));
        }
    }
    // Only roundings of one point are made one here, and not corners that
    // nearly meet: the faces beside this one keep both, and would no longer
    // meet it.
    const Polygon rim = distinct(cap, kOnePoint * on_plane);
    if (rim.size() >= 3) {
        kept.push_back(ordered(rim, plane));
    }
    faces = std::move(kept);
}

/// The planes of a round brilliant `diameter` across with `proportions`
/// and a girdle `girdle` thick, in its local frame (origin at the girdle's
/// centre, z through the table), girdle first, then crown, then pavilion.
std::vector<Plane> round_brilliant_planes(double diameter, double girdle,
                                          const ProportionValues& proportions) {
    const double radius = diameter / 2.0;
    const double half_girdle = girdle / 2.0;
    const double crown = radians(proportions.crown_angle.value());
    const double pavilion = radians(proportions.pavilion_angle.value());
    const double table_corner = proportions.table * radius;
    const double table_height = half_girdle + ((radius - table_corner) * std::tan(crown));
    const double step = 2.0 * kPi / static_cast<double>(kSymmetry);
    const double half_step = step / 2.0;

    std::vector<Plane> planes;
    for (std::size_t index = 0; index < kGirdleFacets; ++index) {
        const double azimuth =
            2.0 * kPi * static_cast<double>(index) / static_cast<double>(kGirdleFacets);
        planes.push_back({.normal = {.x = std::cos(azimuth), .y = std::sin(azimuth), .z = 0.0},
                          .offset = radius});
    }

    planes.push_back({.normal = {.x = 0.0, .y = 0.0, .z = 1.0}, .offset = table_height});
    // Where the table's edge is nearest the axis, half way between two corners.
    const double table_edge = table_corner * std::cos(half_step);
    const double star_tip = table_edge + (proportions.star * (radius - table_edge));
    std::vector<Plane> stars;
    std::vector<Plane> upper_halves;
    for (std::size_t index = 0; index < kSymmetry; ++index) {
        const double azimuth = step * static_cast<double>(index);
        const double next = azimuth + step;
        const double between_mains = azimuth + half_step;
        const Point3 girdle_at = polar(radius, azimuth, half_girdle);
        planes.push_back(plane_at({.x = std::sin(crown) * std::cos(azimuth),
                                   .y = std::sin(crown) * std::sin(azimuth),
                                   .z = std::cos(crown)},
                                  girdle_at));
        // The star's tip, where two bezels and two upper halves meet.
        const Point3 tip =
            polar(star_tip, between_mains,
                  half_girdle + (std::tan(crown) * (radius - (star_tip * std::cos(half_step)))));
        const Point3 hill = polar(radius, between_mains, half_girdle);
        stars.push_back(plane_through(polar(table_corner, azimuth, table_height),
                                      polar(table_corner, next, table_height), tip));
        upper_halves.push_back(plane_through(girdle_at, tip, hill));
        upper_halves.push_back(plane_through(tip, polar(radius, next, half_girdle), hill));
    }
    planes.insert(planes.end(), stars.begin(), stars.end());
    planes.insert(planes.end(), upper_halves.begin(), upper_halves.end());

    const double lower_tip = (1.0 - proportions.lower_half) * radius;
    for (std::size_t index = 0; index < kSymmetry; ++index) {
        const double azimuth = step * static_cast<double>(index);
        planes.push_back(plane_at({.x = std::sin(pavilion) * std::cos(azimuth),
                                   .y = std::sin(pavilion) * std::sin(azimuth),
                                   .z = -std::cos(pavilion)},
                                  polar(radius, azimuth, -half_girdle)));
    }
    for (std::size_t index = 0; index < kSymmetry; ++index) {
        const double azimuth = step * static_cast<double>(index);
        const double between_mains = azimuth + half_step;
        // Where two mains and two lower halves meet.
        const Point3 tip = polar(
            lower_tip, between_mains,
            -half_girdle - (std::tan(pavilion) * (radius - (lower_tip * std::cos(half_step)))));
        const Point3 girdle_at = polar(radius, azimuth, -half_girdle);
        const Point3 hill = polar(radius, between_mains, -half_girdle);
        planes.push_back(plane_through(girdle_at, tip, hill));
        planes.push_back(plane_through(tip, polar(radius, azimuth + step, -half_girdle), hill));
    }
    if (proportions.culet > 0.0) {
        // z ≥ the height at which the mains' ridges, half way between two
        // mains, are culet × radius from the axis: the culet's corners. Its
        // flats, on the mains themselves, are nearer by cos(22.5°).
        const double flat = proportions.culet * radius * std::cos(half_step);
        planes.push_back({.normal = {.x = 0.0, .y = 0.0, .z = -1.0},
                          .offset = half_girdle + (std::tan(pavilion) * (radius - flat))});
    }
    return planes;
}

/// The faces of a round brilliant, in its local frame.
std::vector<Polygon> round_brilliant(double diameter, double girdle,
                                     const ProportionValues& proportions) {
    const double radius = diameter / 2.0;
    const double pavilion = radians(proportions.pavilion_angle.value());
    const double crown = radians(proportions.crown_angle.value());
    const double depth = (girdle / 2.0) + (radius * std::tan(pavilion));
    const double height = (girdle / 2.0) + (radius * std::tan(crown));
    std::vector<Polygon> faces = box(kBoxReach * radius, -depth - radius, height + radius);
    for (const Plane& plane : round_brilliant_planes(diameter, girdle, proportions)) {
        clip(faces, plane, kOnPlane * diameter);
    }
    return faces;
}

// --- Girdle outlines ---------------------------------------------------------

/// A heart's lobes: their radius, as a share of the width.
constexpr double kHeartLobe = 0.3;
/// A cushion's outline: |x / a|⁴ + |y / b|⁴ = 1.
constexpr double kCushionExponent = 4.0;
/// How far, against the length, a point may lie past an arc's end, or two
/// reaches of an outline may differ, and count as one.
constexpr double kOnOutline = 1e-12;
/// How far from y = 0, against the length, a point of a heart's half still
/// lies on the plane the halves join on.
constexpr double kOnJoin = 1e-9;
/// How far a face's unit normal may lean along y and the face still lie in
/// the same plane as its mirror.
constexpr double kSquareToJoin = 1e-9;
/// Girdle facets on a fancy outline's curves, as on a round.
constexpr std::size_t kGirdleTangents = kGirdleFacets;
/// How near, in radians, two tangents' normals may be and be one: nearer
/// than this, the second would add a girdle facet thinner than
/// `kCoincidence`, and leaving it out moves the outline by far less.
constexpr double kSameTangent = 1e-5;
/// A heart half's bezels and mains: from its point (0°) round to its cleft
/// (180°), every 45°.
constexpr std::size_t kHeartHalfMains = 5;

/// Where a girdle outline is touched, and its outward unit normal there;
/// at a corner, one of the normals between those of its two sides.
struct Tangent {
    double x;
    double y;
    double normal_x;
    double normal_y;
    bool corner = false;
};

/// The half-plane normal · p ≤ offset in the girdle plane.
struct Line {
    double normal_x;
    double normal_y;
    double offset;
};

Line line_of(const Tangent& tangent) noexcept {
    return {.normal_x = tangent.normal_x,
            .normal_y = tangent.normal_y,
            .offset = (tangent.normal_x * tangent.x) + (tangent.normal_y * tangent.y)};
}

/// A circle in the girdle plane.
struct Disc {
    double x;
    double y;
    double radius;
};

/// The tangent of `disc` at `point`, which lies on it.
Tangent on_disc(const Disc& disc, double x, double y) noexcept {
    return {.x = x,
            .y = y,
            .normal_x = (x - disc.x) / disc.radius,
            .normal_y = (y - disc.y) / disc.radius};
}

/// A gem's outline: its cut, length (along x) and width (along y).
struct Fancy {
    Cut cut = Cut::RoundBrilliant;
    double length = 0.0;
    double width = 0.0;
    /// How far, in radians as `toward` takes them, a brilliant's mains between
    /// its ends and its sides are turned toward its ends.
    double turn = 0.0;
};

/// The arc through (`centre_x`, width / 2), level there, its centre below,
/// that passes through the point (length / 2, 0): a pear's and a heart's
/// side at +y, a marquise's with `centre_x` 0.
Disc side_arc(double centre_x, const Fancy& fancy) noexcept {
    const double reach = (fancy.length / 2.0) - centre_x;
    const double half_width = fancy.width / 2.0;
    const double radius = ((reach * reach) + (half_width * half_width)) / fancy.width;
    return {.x = centre_x, .y = half_width - radius, .radius = radius};
}

Disc mirrored(const Disc& disc) noexcept {
    return {.x = disc.x, .y = -disc.y, .radius = disc.radius};
}

/// A piece of an outline: the part of `disc` from `from_x` to `to_x` on
/// the side of y that `side` gives (1 for y ≥ 0, −1 for y ≤ 0, 0 both).
struct Arc {
    Disc disc;
    double from_x;
    double to_x;
    double side;
};

/// An outline made of arcs, and its corners, each with the tangents of the
/// arcs that end there and the normal a bezel or a main laid on it takes:
/// square to x at a point, the lobe's at a heart's cleft. A heart's is
/// its half at +y, its corners its point and its cleft.
struct Arcs {
    std::vector<Arc> arcs;
    std::vector<Point2> corners;
    std::vector<Point2> corner_normals;
    std::vector<Tangent> corner_tangents;
};

Arcs arcs_of(const Fancy& fancy) {
    const double half_length = fancy.length / 2.0;
    const double half_width = fancy.width / 2.0;
    Arcs result;
    switch (fancy.cut) {
        case Cut::Marquise: {
            const Disc upper = side_arc(0.0, fancy);
            const Disc lower = mirrored(upper);
            result.arcs = {
                {.disc = upper, .from_x = -half_length, .to_x = half_length, .side = 1.0},
                {.disc = lower, .from_x = -half_length, .to_x = half_length, .side = -1.0}};
            result.corners = {{.x = half_length, .y = 0.0}, {.x = -half_length, .y = 0.0}};
            result.corner_normals = {{.x = 1.0, .y = 0.0}, {.x = -1.0, .y = 0.0}};
            for (const Point2& corner : result.corners) {
                result.corner_tangents.push_back(on_disc(upper, corner.x, corner.y));
                result.corner_tangents.push_back(on_disc(lower, corner.x, corner.y));
            }
            break;
        }
        case Cut::Pear: {
            // A half circle of the width at −x, centred where the arcs meet it.
            const double centre = (fancy.width - fancy.length) / 2.0;
            const Disc upper = side_arc(centre, fancy);
            const Disc lower = mirrored(upper);
            const Disc end{.x = centre, .y = 0.0, .radius = half_width};
            result.arcs = {{.disc = upper, .from_x = centre, .to_x = half_length, .side = 1.0},
                           {.disc = lower, .from_x = centre, .to_x = half_length, .side = -1.0},
                           {.disc = end, .from_x = -half_length, .to_x = centre, .side = 0.0}};
            result.corners = {{.x = half_length, .y = 0.0}};
            result.corner_normals = {{.x = 1.0, .y = 0.0}};
            result.corner_tangents = {on_disc(upper, half_length, 0.0),
                                      on_disc(lower, half_length, 0.0)};
            break;
        }
        case Cut::Heart: {
            const double lobe_radius = kHeartLobe * fancy.width;
            const Disc lobe{.x = -half_length + lobe_radius,
                            .y = half_width - lobe_radius,
                            .radius = lobe_radius};
            const Disc side = side_arc(lobe.x, fancy);
            const double cleft =
                lobe.x - std::sqrt((lobe.radius * lobe.radius) - (lobe.y * lobe.y));
            result.arcs = {{.disc = side, .from_x = lobe.x, .to_x = half_length, .side = 1.0},
                           {.disc = lobe, .from_x = -half_length, .to_x = lobe.x, .side = 1.0}};
            result.corners = {{.x = half_length, .y = 0.0}, {.x = cleft, .y = 0.0}};
            result.corner_tangents = {on_disc(side, half_length, 0.0), on_disc(lobe, cleft, 0.0)};
            const Tangent in_cleft = result.corner_tangents.back();
            result.corner_normals = {{.x = 1.0, .y = 0.0},
                                     {.x = in_cleft.normal_x, .y = in_cleft.normal_y}};
            break;
        }
        default:
            std::abort();  // Only these three are made of arcs.
    }
    return result;
}

/// Where the outline of `fancy` (a heart's half at +y) is touched by a
/// line whose outward normal is at `angle` (radians from x toward y): the
/// point of the outline farthest along that normal.
Tangent tangent_at(const Fancy& fancy, double angle) {
    const double normal_x = std::cos(angle);
    const double normal_y = std::sin(angle);
    const double half_length = fancy.length / 2.0;
    const double half_width = fancy.width / 2.0;
    switch (fancy.cut) {
        case Cut::RoundBrilliant:
            return {.x = half_width * normal_x,
                    .y = half_width * normal_y,
                    .normal_x = normal_x,
                    .normal_y = normal_y};
        case Cut::Oval: {
            const double scale = std::hypot(half_length * normal_x, half_width * normal_y);
            return {.x = half_length * half_length * normal_x / scale,
                    .y = half_width * half_width * normal_y / scale,
                    .normal_x = normal_x,
                    .normal_y = normal_y};
        }
        case Cut::Cushion: {
            // The gradient of |x / a|⁴ + |y / b|⁴ along the normal.
            const double power = kCushionExponent / 3.0;
            const double scale = std::pow(std::pow(half_length * std::abs(normal_x), power) +
                                              std::pow(half_width * std::abs(normal_y), power),
                                          -1.0 / kCushionExponent);
            return {
                .x = std::copysign(
                    half_length * std::cbrt(half_length * std::abs(normal_x)) * scale, normal_x),
                .y = std::copysign(half_width * std::cbrt(half_width * std::abs(normal_y)) * scale,
                                   normal_y),
                .normal_x = normal_x,
                .normal_y = normal_y};
        }
        case Cut::Marquise:
        case Cut::Pear:
        case Cut::Heart: {
            const Arcs arcs = arcs_of(fancy);
            const double slack = kOnOutline * fancy.length;
            std::optional<Tangent> best;
            double farthest = 0.0;
            for (const Arc& arc : arcs.arcs) {
                const double x = arc.disc.x + (arc.disc.radius * normal_x);
                const double y = arc.disc.y + (arc.disc.radius * normal_y);
                const bool on_arc =
                    x >= arc.from_x - slack && x <= arc.to_x + slack && arc.side * y >= -slack;
                const double reach = (normal_x * x) + (normal_y * y);
                if (on_arc && (!best || reach > farthest)) {
                    best = Tangent{.x = x, .y = y, .normal_x = normal_x, .normal_y = normal_y};
                    farthest = reach;
                }
            }
            for (const Point2& corner : arcs.corners) {
                const double reach = (normal_x * corner.x) + (normal_y * corner.y);
                if (!best || reach > farthest + slack) {
                    best = Tangent{.x = corner.x,
                                   .y = corner.y,
                                   .normal_x = normal_x,
                                   .normal_y = normal_y,
                                   .corner = true};
                    farthest = reach;
                }
            }
            // Every outline here has a corner, which the loop above always takes
            // when nothing farther is found: the fallback is never returned.
            return best.value_or(
                Tangent{.x = 0.0, .y = 0.0, .normal_x = normal_x, .normal_y = normal_y});
        }
        case Cut::Emerald:
        case Cut::Asscher:
        case Cut::Baguette:
        case Cut::Princess:
        case Cut::RoundCabochon:
        case Cut::OvalCabochon:
            break;
    }
    std::abort();  // A brilliant only: the others' outlines are not tangents.
}

using Polygon2 = std::vector<Point2>;

/// `polygon`, convex, less what lies outside `line`; `on_line` is how far
/// outside a point still lies on it.
void clip(Polygon2& polygon, const Line& line, double on_line) {
    const auto side = [&line](const Point2& point) {
        return (line.normal_x * point.x) + (line.normal_y * point.y) - line.offset;
    };
    Polygon2 kept;
    for (std::size_t index = 0; index < polygon.size(); ++index) {
        const Point2& from = polygon.at(index);
        const Point2& to = polygon.at((index + 1) % polygon.size());
        const double from_side = side(from);
        const double to_side = side(to);
        if (from_side <= on_line) {
            kept.push_back(from);
        }
        if ((from_side < -on_line && to_side > on_line) ||
            (from_side > on_line && to_side < -on_line)) {
            const double along = from_side / (from_side - to_side);
            kept.push_back(
                {.x = from.x + (along * (to.x - from.x)), .y = from.y + (along * (to.y - from.y))});
        }
    }
    // Each point compared with the last one kept, as `unique_copy` does.
    Polygon2 distinct_points;
    std::ranges::unique_copy(kept, std::back_inserter(distinct_points),
                             [](const Point2& kept_point, const Point2& point) {
                                 return std::hypot(point.x - kept_point.x, point.y - kept_point.y) <
                                        kCoincidence;
                             });
    while (distinct_points.size() > 1 &&
           std::hypot(distinct_points.front().x - distinct_points.back().x,
                      distinct_points.front().y - distinct_points.back().y) < kCoincidence) {
        distinct_points.pop_back();
    }
    polygon = std::move(distinct_points);
}

/// `polygon` less every point on the straight line between its neighbours.
Polygon2 without_straight_points(const Polygon2& polygon, double length) {
    Polygon2 kept;
    for (std::size_t index = 0; index < polygon.size(); ++index) {
        const Point2& before = polygon.at((index + polygon.size() - 1) % polygon.size());
        const Point2& here = polygon.at(index);
        const Point2& after = polygon.at((index + 1) % polygon.size());
        const double turn =
            ((here.x - before.x) * (after.y - here.y)) - ((here.y - before.y) * (after.x - here.x));
        if (std::abs(turn) > kOnOutline * length * length) {
            kept.push_back(here);
        }
    }
    return kept;
}

// --- Fancy brilliants --------------------------------------------------------

/// The point in the girdle plane where `first`'s normal · p is
/// `first_offset` and `second`'s is `second_offset`.
Point2 meet(const Tangent& first, double first_offset, const Tangent& second,
            double second_offset) noexcept {
    const double determinant =
        (first.normal_x * second.normal_y) - (first.normal_y * second.normal_x);
    return {
        .x = ((first_offset * second.normal_y) - (second_offset * first.normal_y)) / determinant,
        .y = ((first.normal_x * second_offset) - (second.normal_x * first_offset)) / determinant};
}

double support(const Tangent& tangent) noexcept { return line_of(tangent).offset; }

/// The tangent `own` meets its neighbour `neighbour` with: its own, or, on
/// a corner, that of the arc leaving the corner toward `neighbour`.
Tangent facing(const Fancy& fancy, const Tangent& own, const Tangent& neighbour) {
    if (!own.corner) {
        return own;
    }
    const double slack = kOnOutline * fancy.length;
    Tangent best = own;
    double nearest = -std::numeric_limits<double>::infinity();
    for (const Tangent& side : arcs_of(fancy).corner_tangents) {
        const double along =
            (side.normal_x * neighbour.normal_x) + (side.normal_y * neighbour.normal_y);
        if (std::hypot(side.x - own.x, side.y - own.y) <= slack && along > nearest) {
            best = side;
            nearest = along;
        }
    }
    return best;
}

/// How far from the origin the ray along the unit (`along_x`, `along_y`)
/// last leaves `disc`.
double exit_from(const Disc& disc, double along_x, double along_y) noexcept {
    const double along = (along_x * disc.x) + (along_y * disc.y);
    const double rest = (disc.x * disc.x) + (disc.y * disc.y) - (disc.radius * disc.radius);
    return along + std::sqrt(std::max((along * along) - rest, 0.0));
}

/// Where, on x, a fancy outline's facets are laid out from: its centre,
/// but a pear's half circle's and a heart's lobes' centre.
double layout_centre(const Fancy& fancy) noexcept {
    const double half_length = fancy.length / 2.0;
    const double half_width = fancy.width / 2.0;
    switch (fancy.cut) {
        case Cut::Pear:
            return half_width - half_length;
        case Cut::Heart:
            return (kHeartLobe * fancy.width) - half_length;
        default:
            return 0.0;
    }
}

/// Where the outline of `fancy` (a heart's half at +y) meets the ray from
/// `layout_centre` toward its reach × (cos `stretched`, sin `stretched`),
/// with the outline's normal there: the places a bezel, a main or the
/// halves between them are laid on. The reach is from there to the
/// outline's ends and sides. An ellipse's point at its parameter
/// `stretched`; at a corner, the normal the corner gives a main.
Tangent toward(const Fancy& fancy, double stretched) {
    const double half_length = fancy.length / 2.0;
    const double half_width = fancy.width / 2.0;
    const double centre = layout_centre(fancy);
    const double cosine = std::cos(stretched);
    const double reach_x = (cosine >= 0.0 ? half_length - centre : half_length + centre) * cosine;
    const double reach_y = half_width * std::sin(stretched);
    const double norm = std::hypot(reach_x, reach_y);
    const double along_x = reach_x / norm;
    const double along_y = reach_y / norm;
    switch (fancy.cut) {
        case Cut::Oval: {
            const Tangent touched{.x = reach_x,
                                  .y = reach_y,
                                  .normal_x = half_width * std::cos(stretched),
                                  .normal_y = half_length * std::sin(stretched)};
            const double scale = std::hypot(touched.normal_x, touched.normal_y);
            return {.x = touched.x,
                    .y = touched.y,
                    .normal_x = touched.normal_x / scale,
                    .normal_y = touched.normal_y / scale};
        }
        case Cut::Cushion: {
            const double reach =
                std::pow(std::pow(std::abs(along_x) / half_length, kCushionExponent) +
                             std::pow(std::abs(along_y) / half_width, kCushionExponent),
                         -1.0 / kCushionExponent);
            const double x = reach * along_x;
            const double y = reach * along_y;
            const double normal_x = x * x * x / std::pow(half_length, kCushionExponent);
            const double normal_y = y * y * y / std::pow(half_width, kCushionExponent);
            const double scale = std::hypot(normal_x, normal_y);
            return {.x = x, .y = y, .normal_x = normal_x / scale, .normal_y = normal_y / scale};
        }
        case Cut::Marquise:
        case Cut::Pear:
        case Cut::Heart: {
            const Arcs arcs = arcs_of(fancy);
            const double slack = kOnOutline * fancy.length;
            for (std::size_t index = 0; index < arcs.corners.size(); ++index) {
                const Point2& corner = arcs.corners.at(index);
                const double across = (along_x * corner.y) - (along_y * (corner.x - centre));
                if (std::abs(across) <= slack &&
                    (along_x * (corner.x - centre)) + (along_y * corner.y) > 0.0) {
                    const Point2& normal = arcs.corner_normals.at(index);
                    return {.x = corner.x,
                            .y = corner.y,
                            .normal_x = normal.x,
                            .normal_y = normal.y,
                            .corner = true};
                }
            }
            std::optional<Tangent> nearest;
            double nearest_reach = 0.0;
            for (const Arc& arc : arcs.arcs) {
                const Disc seen{
                    .x = arc.disc.x - centre, .y = arc.disc.y, .radius = arc.disc.radius};
                const double reach = exit_from(seen, along_x, along_y);
                const double x = centre + (reach * along_x);
                const double y = reach * along_y;
                const bool on_arc =
                    x >= arc.from_x - slack && x <= arc.to_x + slack && arc.side * y >= -slack;
                if (on_arc && (!nearest || reach < nearest_reach)) {
                    nearest = on_disc(arc.disc, x, y);
                    nearest_reach = reach;
                }
            }
            // A ray from inside the outline leaves it on some arc: the fallback,
            // the layout centre, is never returned.
            return nearest.value_or(
                Tangent{.x = centre, .y = 0.0, .normal_x = along_x, .normal_y = along_y});
        }
        case Cut::RoundBrilliant:
        case Cut::Emerald:
        case Cut::Asscher:
        case Cut::Baguette:
        case Cut::Princess:
        case Cut::RoundCabochon:
        case Cut::OvalCabochon:
            break;
    }
    std::abort();  // A fancy brilliant only.
}

/// Enough halvings to find a place to far below `kCoincidence`.
constexpr std::size_t kHalvings = 60;

/// How far the outline of `fancy` (a heart's half at +y) bulges past the
/// chord from `from` to `to`, two places on it, counter-clockwise.
double bulge(const Fancy& fancy, const Tangent& from, const Tangent& to) {
    const double normal_x = to.y - from.y;
    const double normal_y = from.x - to.x;
    const Tangent farthest = tangent_at(fancy, std::atan2(normal_y, normal_x));
    return ((normal_x * (farthest.x - from.x)) + (normal_y * (farthest.y - from.y))) /
           std::hypot(normal_x, normal_y);
}

/// Where the facets of `fancy` (a heart's half at +y) are laid round its
/// girdle, counter-clockwise: the bezels and the mains on `mains`, and the
/// halves between two of them meeting on the hill between, the hill at each
/// index after the main there.
struct Layout {
    std::vector<Tangent> mains;
    std::vector<Tangent> hills;
};

/// The mains, one every 45° as `toward` stretches them, but for the outline's
/// `turn`; and the hills,
/// where the outline bulges as far past the chord from the main before as
/// past the chord to the main after, so that neither half beside one cuts
/// deeper into the girdle than the other. On a round, half way between.
Layout layout_of(const Fancy& fancy) {
    const bool half = fancy.cut == Cut::Heart;
    const std::size_t gaps = half ? kHeartHalfMains - 1 : kSymmetry;
    const double step = 2.0 * kPi / static_cast<double>(kSymmetry);
    Layout layout;
    const auto angle_of = [&](std::size_t index) {
        const double angle = step * static_cast<double>(index);
        switch (index % 4) {
            case 1:
                return angle - fancy.turn;
            case 3:
                return angle + fancy.turn;
            default:
                return angle;  // On an end or a side.
        }
    };
    for (std::size_t index = 0; index < gaps; ++index) {
        const double angle = angle_of(index);
        const double next_angle = angle_of(index + 1);
        const Tangent main = toward(fancy, angle);
        const Tangent next = toward(fancy, next_angle);
        double before = angle;
        double after = next_angle;
        for (std::size_t halving = 0; halving < kHalvings; ++halving) {
            const double middle = (before + after) / 2.0;
            const Tangent hill = toward(fancy, middle);
            (bulge(fancy, main, hill) < bulge(fancy, hill, next) ? before : after) = middle;
        }
        const double level = (before + after) / 2.0;
        layout.mains.push_back(main);
        layout.hills.push_back(toward(fancy, level));
    }
    if (half) {
        layout.mains.push_back(toward(fancy, kPi));
    }
    return layout;
}

/// The tangents the girdle facets of `fancy` (a heart's half at +y) are
/// laid on: where the bezels, the mains and the halves between them touch
/// it, `layout`; the two sides of every corner; and where the normal turns
/// by every 5.625° on its curves, but for any within half that of one of
/// those.
std::vector<Tangent> girdle_tangents(const Fancy& fancy, const Layout& layout) {
    const double step = 2.0 * kPi / static_cast<double>(kGirdleTangents);
    std::vector<Tangent> laid;
    for (std::size_t index = 0; index < layout.mains.size(); ++index) {
        if (!layout.mains.at(index).corner) {
            laid.push_back(layout.mains.at(index));
        }
        if (index < layout.hills.size()) {
            laid.push_back(layout.hills.at(index));
        }
    }
    // The longest and widest places, where no laid tangent already touches.
    const auto turn_between = [](const Tangent& one, const Tangent& other) {
        return std::abs(
            std::atan2((one.normal_x * other.normal_y) - (one.normal_y * other.normal_x),
                       (one.normal_x * other.normal_x) + (one.normal_y * other.normal_y)));
    };
    for (std::size_t quarter = 0; quarter < 4; ++quarter) {
        const Tangent extreme = tangent_at(fancy, kPi / 2.0 * static_cast<double>(quarter));
        const bool touched = std::ranges::any_of(
            laid, [&](const Tangent& each) { return turn_between(each, extreme) < kSameTangent; });
        if (!extreme.corner && !touched) {
            laid.push_back(extreme);
        }
    }
    // Both sides of every corner, which a step's tangent must not come near
    // either: one a hair beside a corner would cut a sliver of a facet.
    std::vector<Tangent> placed = laid;
    if (fancy.cut == Cut::Marquise || fancy.cut == Cut::Pear || fancy.cut == Cut::Heart) {
        const Arcs arcs = arcs_of(fancy);
        placed.insert(placed.end(), arcs.corner_tangents.begin(), arcs.corner_tangents.end());
    }
    std::vector<Tangent> tangents = placed;
    const double half_step = step / 2.0;
    for (std::size_t index = 0; index < kGirdleTangents; ++index) {
        const Tangent tangent = tangent_at(fancy, step * static_cast<double>(index));
        const bool near_placed = std::ranges::any_of(
            placed, [&](const Tangent& each) { return turn_between(each, tangent) < half_step; });
        if (!tangent.corner && !near_placed) {
            tangents.push_back(tangent);
        }
    }
    return tangents;
}

/// The ridge two bezels (or two mains) meet along, in the girdle plane:
/// where it lies `inset` in from the tangents `first` and `second` they
/// rise from, square to each.
Point2 ridge_at(const Tangent& first, const Tangent& second, double inset) noexcept {
    return meet(first, support(first) - inset, second, support(second) - inset);
}

/// How far in the ridge of `first` and `second` comes nearest `target`,
/// held between `least` and `most`.
double inset_nearest(const Tangent& first, const Tangent& second, const Point2& target,
                     double least, double most) noexcept {
    const Point2 outer = ridge_at(first, second, 0.0);
    const Point2 inner = ridge_at(first, second, 1.0);
    const double run_x = inner.x - outer.x;
    const double run_y = inner.y - outer.y;
    return std::clamp((((target.x - outer.x) * run_x) + ((target.y - outer.y) * run_y)) /
                          ((run_x * run_x) + (run_y * run_y)),
                      least, most);
}

/// Where, between `good` (an inset `wrong` refuses not) and `bad` (one it
/// refuses), `wrong` begins to refuse: the last inset found that it does
/// not, after `kHalvings` halvings.
template <typename Wrong>
double last_good(double good, double bad, const Wrong& wrong) {
    for (std::size_t halving = 0; halving < kHalvings; ++halving) {
        const double middle = (good + bad) / 2.0;
        (wrong(middle) ? bad : good) = middle;
    }
    return good;
}

/// How many places between two insets are tried for one that will do.
constexpr std::size_t kTries = 32;

/// The inset nearest `from`, on the way to `to`, that `wrong` does not
/// refuse; none if it refuses every one tried.
template <typename Wrong>
std::optional<double> first_good(double from, double to, const Wrong& wrong) {
    if (!wrong(from)) {
        return from;
    }
    double refused = from;
    for (std::size_t tried = 1; tried <= kTries; ++tried) {
        const double at =
            from + ((to - from) * static_cast<double>(tried) / static_cast<double>(kTries));
        if (!wrong(at)) {
            return last_good(at, refused, wrong);
        }
        refused = at;
    }
    return std::nullopt;
}

/// How far in the ridge of `first` and `second` crosses the line through
/// `from` and `to`, and whether it starts, at the girdle, to the line's left
/// (looking from `from` to `to`); none where the two run parallel.
struct Crossing {
    double inset;
    bool starts_left;
};
std::optional<Crossing> ridge_crossing(const Tangent& first, const Tangent& second,
                                       const Point2& from, const Point2& to) noexcept {
    const Point2 outer = ridge_at(first, second, 0.0);
    const Point2 inner = ridge_at(first, second, 1.0);
    const double along_x = to.x - from.x;
    const double along_y = to.y - from.y;
    const auto left_of = [&](const Point2& point) {
        return (along_x * (point.y - from.y)) - (along_y * (point.x - from.x));
    };
    const double start = left_of(outer);
    const double turn = left_of(inner) - start;
    if (std::abs(turn) <= 0.0) {
        return std::nullopt;
    }
    return Crossing{.inset = -start / turn, .starts_left = start > 0.0};
}

/// How far in the ridge of `first` and `second` first leaves the wedge from
/// `centre` between `one` and `other`; infinity where it never does.
double inset_leaving_wedge(const Tangent& first, const Tangent& second, const Point2& centre,
                           const Tangent& one, const Tangent& other) noexcept {
    double least = std::numeric_limits<double>::infinity();
    for (const Tangent* through : {&one, &other}) {
        const std::optional<Crossing> found =
            ridge_crossing(first, second, centre, {.x = through->x, .y = through->y});
        if (found && found->inset > 0.0) {
            least = std::min(least, found->inset);
        }
    }
    return least;
}

/// How far in the ridge of `first` and `second` must be to lie inside the
/// chords from `one` to `hill` and from `hill` to `other`, which run
/// counter-clockwise round the girdle; zero where it starts inside both.
double inset_within_chords(const Tangent& first, const Tangent& second, const Tangent& one,
                           const Tangent& hill, const Tangent& other) noexcept {
    double least = 0.0;
    const std::array<std::array<Point2, 2>, 2> chords{
        {{{{.x = one.x, .y = one.y}, {.x = hill.x, .y = hill.y}}},
         {{{.x = hill.x, .y = hill.y}, {.x = other.x, .y = other.y}}}}};
    for (const auto& [from, to] : chords) {
        const std::optional<Crossing> found = ridge_crossing(first, second, from, to);
        if (found && !found->starts_left && found->inset > 0.0) {
            least = std::max(least, found->inset);
        }
    }
    return least;
}

/// The outline of `fancy`, the polygon the girdle facets on `tangents`
/// make; a heart's half at +y, closed along y = 0.
Polygon2 girdle_polygon(const Fancy& fancy, const std::vector<Tangent>& tangents) {
    const double reach = fancy.length;
    Polygon2 polygon{{.x = -reach, .y = -reach},
                     {.x = reach, .y = -reach},
                     {.x = reach, .y = reach},
                     {.x = -reach, .y = reach}};
    const double on_line = kOnPlane * fancy.length;
    for (const Tangent& tangent : tangents) {
        clip(polygon, line_of(tangent), on_line);
    }
    if (fancy.cut == Cut::Heart) {
        clip(polygon, {.normal_x = 0.0, .normal_y = -1.0, .offset = 0.0}, on_line);
    }
    return polygon;
}

/// The least a fancy brilliant's crown, or its pavilion, leaves of its half
/// of the girdle's thickness, where the halves and the stars cut deepest.
/// A round's halves leave 0.43 of it at the standard proportions.
constexpr double kGirdleLeft = 0.25;

/// A fancy brilliant's crown (`up` 1) or its pavilion (`up` −1): half the
/// girdle's thickness, and how far its bezels or its mains rise away from
/// the girdle plane for each millimetre in.
struct Flank {
    double up;
    double half_girdle;
    double slope;
};

/// The point above (`x`, `y`) of the girdle plane, `rise` beyond the edge
/// of the girdle.
Point3 raised(const Flank& flank, double x, double y, double rise) noexcept {
    return {.x = x, .y = y, .z = flank.up * (flank.half_girdle + rise)};
}

/// How far beyond the edge of the girdle `point` is.
double rise_of(const Flank& flank, const Point3& point) noexcept {
    return (flank.up * point.z) - flank.half_girdle;
}

/// How far `plane` leaves the girdle standing, from the girdle plane, where
/// it cuts `outline` deepest.
double girdle_left(const Plane& plane, const Polygon2& outline) {
    double least = std::numeric_limits<double>::infinity();
    for (const Point2& point : outline) {
        const double reach = (plane.normal.x * point.x) + (plane.normal.y * point.y);
        least = std::min(least, (plane.offset - reach) / std::abs(plane.normal.z));
    }
    return least;
}

/// The stretch of girdle between two mains: the mains, the hill between
/// them, and the tangent each main meets the other with (`facing`).
struct Gap {
    Tangent main;
    Tangent next;
    Tangent hill;
    Tangent main_side;
    Tangent next_side;
};

/// Whether `main` lies on a point, where the outline leaves it otherwise
/// than the main faces: `side` is the tangent it leaves by.
bool on_point(const Tangent& main, const Tangent& side) noexcept {
    return main.normal_x != side.normal_x || main.normal_y != side.normal_y;
}

/// The plane of the bezel or the main that touches the girdle at `main`:
/// at the flank's slope; or, on a point, through `tip`, where the stars or
/// the lower halves beside it meet the halves, as every bezel and main of a
/// round does of itself. That is shallower.
Plane main_plane(const Flank& flank, const Tangent& main, const Tangent& side, const Point3& tip) {
    double slope = flank.slope;
    if (on_point(main, side)) {
        slope = rise_of(flank, tip) /
                ((main.normal_x * (main.x - tip.x)) + (main.normal_y * (main.y - tip.y)));
    }
    const double norm = std::hypot(slope, 1.0);
    return plane_at({.x = slope * main.normal_x / norm,
                     .y = slope * main.normal_y / norm,
                     .z = flank.up / norm},
                    raised(flank, main.x, main.y, 0.0));
}

/// Where `bezel`, which touches the girdle at `main`, reaches the height
/// `z`, straight in from there: a corner of the table.
Point3 corner_of_table(const Plane& bezel, const Tangent& main, double z) noexcept {
    const double lean = (bezel.normal.x * main.normal_x) + (bezel.normal.y * main.normal_y);
    const double at_main = (bezel.normal.x * main.x) + (bezel.normal.y * main.y);
    const double in = (at_main + (bezel.normal.z * z) - bezel.offset) / lean;
    return {.x = main.x - (in * main.normal_x), .y = main.y - (in * main.normal_y), .z = z};
}

/// The two halves between the mains of `gap`, meeting at `tip` and over the
/// hill, `over_hill` beyond the edge of the girdle there.
std::array<Plane, 2> halves_over(const Flank& flank, const Gap& gap, const Point3& tip,
                                 double over_hill, const Point3& inside) noexcept {
    const Point3 hill = raised(flank, gap.hill.x, gap.hill.y, over_hill);
    return {plane_through(raised(flank, gap.main.x, gap.main.y, 0.0), tip, hill, inside),
            plane_through(tip, raised(flank, gap.next.x, gap.next.y, 0.0), hill, inside)};
}

/// The two halves between the mains of `gap`, meeting at `tip`: over the
/// hill at the edge of the girdle, as on a round, or as far beyond it as it
/// takes to leave `kGirdleLeft` of the girdle all along `outline`. Raised
/// that way a half turns about the line from its main to the tip, toward
/// the plane on `main_side` (`next_side`), which cuts no girdle: no farther
/// than that is ever needed.
std::array<Plane, 2> halves_between(const Flank& flank, const Gap& gap, const Point3& tip,
                                    const Polygon2& outline, const Point3& inside) {
    const double left = kGirdleLeft * flank.half_girdle;
    std::array<double, 2> most{};
    double over_hill = 0.0;
    for (std::size_t which = 0; which < most.size(); ++which) {
        const Tangent& side = which == 0 ? gap.main_side : gap.next_side;
        most.at(which) = flank.slope * (support(side) - (side.normal_x * gap.hill.x) -
                                        (side.normal_y * gap.hill.y));
        const auto too_deep = [&](double rise) {
            return girdle_left(halves_over(flank, gap, tip, rise, inside).at(which), outline) <
                   left;
        };
        if (too_deep(0.0)) {
            over_hill = std::max(over_hill, last_good(most.at(which), 0.0, too_deep));
        }
    }
    return {halves_over(flank, gap, tip, std::min(over_hill, most.front()), inside).front(),
            halves_over(flank, gap, tip, std::min(over_hill, most.back()), inside).back()};
}

/// The planes of the fancy brilliant `fancy` with a girdle `girdle` thick
/// and `proportions` (fractions of its width), girdle first, then crown,
/// then pavilion; for `upper_half`, a heart's half at +y, the plane y = 0
/// first, and the bezels and mains from its point round to its cleft.
std::vector<Plane> fancy_planes(const Fancy& fancy, double girdle,
                                const ProportionValues& proportions, bool upper_half) {
    const double half_width = fancy.width / 2.0;
    const double half_girdle = girdle / 2.0;
    const double crown = radians(proportions.crown_angle.value());
    const double pavilion = radians(proportions.pavilion_angle.value());
    const Flank above{.up = 1.0, .half_girdle = half_girdle, .slope = std::tan(crown)};
    const Flank below{.up = -1.0, .half_girdle = half_girdle, .slope = std::tan(pavilion)};
    // The crown as high, from the girdle to the table, as a round's of the
    // width: the bezels reach the table this far in from the girdle.
    const double table_inset = half_width * (1.0 - proportions.table);
    const double table_height = half_girdle + (table_inset * above.slope);
    const double half_step = kPi / static_cast<double>(kSymmetry);
    // How far in from the girdle, square to the mains, a round brilliant as
    // wide has its lower halves' tips.
    const double lower_inset =
        (1.0 - ((1.0 - proportions.lower_half) * std::cos(half_step))) * half_width;
    const Point3 inside{
        .x = layout_centre(fancy), .y = upper_half ? fancy.width / 4.0 : 0.0, .z = 0.0};
    // A star's tip stays clear of the table and of the girdle.
    constexpr double kClear = 0.05;

    const Layout layout = layout_of(fancy);
    const std::vector<Tangent> tangents = girdle_tangents(fancy, layout);
    const Polygon2 outline = girdle_polygon(fancy, tangents);
    std::vector<Plane> planes;
    if (upper_half) {
        planes.push_back({.normal = {.x = 0.0, .y = -1.0, .z = 0.0}, .offset = 0.0});
    }
    for (const Tangent& tangent : tangents) {
        const Line line = line_of(tangent);
        planes.push_back(
            {.normal = {.x = line.normal_x, .y = line.normal_y, .z = 0.0}, .offset = line.offset});
    }
    planes.push_back({.normal = {.x = 0.0, .y = 0.0, .z = 1.0}, .offset = table_height});

    std::vector<Plane> bezels;
    std::vector<Plane> stars;
    std::vector<Plane> upper_halves;
    std::vector<Plane> lower_mains;
    std::vector<Plane> lower_halves;
    for (std::size_t index = 0; index < layout.hills.size(); ++index) {
        const Tangent& main = layout.mains.at(index);
        const Tangent& next = layout.mains.at((index + 1) % layout.mains.size());
        const Gap gap{.main = main,
                      .next = next,
                      .hill = layout.hills.at(index),
                      .main_side = facing(fancy, main, next),
                      .next_side = facing(fancy, next, main)};
        const Tangent& hill = gap.hill;

        // The star's tip, where two bezels and two upper halves meet: on the
        // bezels' ridge, nearest the share `star` of the way from the
        // table's edge to the girdle, as GIA measures a star.
        const auto star_tip_at = [&](double inset) {
            const Point2 at = ridge_at(gap.main_side, gap.next_side, inset);
            return raised(above, at.x, at.y, inset * above.slope);
        };
        const auto table_corner_at = [&](const Tangent& touched, const Tangent& side,
                                         const Point3& tip) {
            return corner_of_table(main_plane(above, touched, side, tip), touched, table_height);
        };
        const auto star_through = [&](const Point3& tip) {
            return plane_through(table_corner_at(main, gap.main_side, tip),
                                 table_corner_at(next, gap.next_side, tip), tip, inside);
        };
        // The middle of the table's edge, a corner of it on a point taken
        // where the ridge of the arcs that meet there reaches the table.
        const auto straight_in = [&](const Tangent& from, const Tangent& side) {
            const double inset =
                table_inset / ((from.normal_x * side.normal_x) + (from.normal_y * side.normal_y));
            return Point2{.x = from.x - (inset * from.normal_x),
                          .y = from.y - (inset * from.normal_y)};
        };
        const Point2 first_corner = straight_in(main, gap.main_side);
        const Point2 second_corner = straight_in(next, gap.next_side);
        const Point2 edge{.x = (first_corner.x + second_corner.x) / 2.0,
                          .y = (first_corner.y + second_corner.y) / 2.0};
        const Point2 star_target{.x = edge.x + (proportions.star * (hill.x - edge.x)),
                                 .y = edge.y + (proportions.star * (hill.y - edge.y))};
        // Never so low that it lies outside the girdle between the main and
        // the hill, or the hill and the next main, which would turn an upper
        // half over.
        const double lowest = inset_within_chords(gap.main_side, gap.next_side, main, hill, next) +
                              (kClear * table_inset);
        // On a long or pointed cut the chords can hold it farther in than
        // the table's edge: then it lies there, at `lowest`.
        const double highest = std::max(lowest, (1.0 - kClear) * table_inset);
        // Nor, by a point, so low that the star comes down to the girdle, or
        // that the point's bezel, which the tip makes shallower, no longer
        // reaches past the corners of the table beside its own.
        const auto short_of = [&](const Tangent& touched, const Point3& own, const Point3& other) {
            return ((own.x - other.x) * touched.normal_x) + ((own.y - other.y) * touched.normal_y) <
                   kClear * table_inset;
        };
        const auto star_too_low = [&](double inset) {
            const Point3 tip = star_tip_at(inset);
            const Point3 first = table_corner_at(main, gap.main_side, tip);
            const Point3 second = table_corner_at(next, gap.next_side, tip);
            return (on_point(main, gap.main_side) && short_of(main, first, second)) ||
                   (on_point(next, gap.next_side) && short_of(next, second, first)) ||
                   girdle_left(star_through(tip), outline) < kGirdleLeft * half_girdle;
        };
        const double wanted =
            inset_nearest(gap.main_side, gap.next_side, star_target, lowest, highest);
        const double star_inset = first_good(wanted, highest, star_too_low).value_or(wanted);
        const Point3 tip = star_tip_at(star_inset);
        stars.push_back(star_through(tip));
        std::ranges::copy(halves_between(above, gap, tip, outline, inside),
                          std::back_inserter(upper_halves));

        // Where two mains and two lower halves meet: on the mains' ridge, as
        // far down the pavilion as on a round of these proportions; but
        // deeper, if need be, so that no lower half is shallower than the
        // mains beside it and cuts into the keel or the culet.
        const auto lower_tip_at = [&](double inset) {
            const Point2 at = ridge_at(gap.main_side, gap.next_side, inset);
            return raised(below, at.x, at.y, inset * below.slope);
        };
        const auto shallower_than_pavilion = [&](double inset) {
            return std::ranges::any_of(
                halves_over(below, gap, lower_tip_at(inset), 0.0, inside),
                [&](const Plane& half) { return -half.normal.z > std::cos(pavilion); });
        };
        // On a long or pointed cut the mains' ridge can leave the wedge
        // from the centre between this pair of mains before it is that far
        // in: the tip stays inside the wedge, or its lower halves would
        // reach across the keel.
        const double deepest =
            (1.0 - kClear) *
            std::min(half_width, inset_leaving_wedge(gap.main_side, gap.next_side,
                                                     {.x = inside.x, .y = 0.0}, main, next));
        const double as_on_a_round = std::min(lower_inset, deepest);
        const Point3 lower_tip = lower_tip_at(
            first_good(as_on_a_round, deepest, shallower_than_pavilion).value_or(as_on_a_round));
        std::ranges::copy(halves_between(below, gap, lower_tip, outline, inside),
                          std::back_inserter(lower_halves));

        bezels.push_back(main_plane(above, main, gap.main_side, tip));
        lower_mains.push_back(main_plane(below, main, gap.main_side, lower_tip));
        if (upper_half && index + 1 == layout.hills.size()) {
            bezels.push_back(main_plane(above, next, gap.next_side, tip));
            lower_mains.push_back(main_plane(below, next, gap.next_side, lower_tip));
        }
    }
    for (const std::vector<Plane>* laid :
         {&bezels, &stars, &upper_halves, &lower_mains, &lower_halves}) {
        planes.insert(planes.end(), laid->begin(), laid->end());
    }
    if (proportions.culet > 0.0) {
        // As on a round, across the width.
        const double flat = proportions.culet * half_width * std::cos(half_step);
        planes.push_back({.normal = {.x = 0.0, .y = 0.0, .z = -1.0},
                          .offset = half_girdle + (below.slope * (half_width - flat))});
    }
    return planes;
}

/// The faces of the fancy brilliant `fancy` (or, for `upper_half`, of a
/// heart's half at +y), in its local frame.
std::vector<Polygon> fancy_brilliant(const Fancy& fancy, double girdle,
                                     const ProportionValues& proportions, bool upper_half) {
    const double reach = fancy.length / 2.0;
    const double depth =
        (girdle / 2.0) + (reach * std::tan(radians(proportions.pavilion_angle.value())));
    const double height =
        (girdle / 2.0) + (reach * std::tan(radians(proportions.crown_angle.value())));
    std::vector<Polygon> faces = box(kBoxReach * reach, -depth - reach, height + reach);
    for (const Plane& plane : fancy_planes(fancy, girdle, proportions, upper_half)) {
        clip(faces, plane, kOnPlane * fancy.length);
    }
    return faces;
}

/// A polyhedron in its local frame, before it is placed.
struct Indexed {
    std::vector<Point3> positions;
    std::vector<std::vector<std::uint32_t>> faces;
    /// For each face, the index of the polygon it was made from.
    std::vector<std::size_t> made_from;
    /// The farthest any point was moved to make it one with another.
    double moved = 0.0;
};

/// `faces` as one position per point, within `kCoincidence`, and each face
/// by index; a face left with fewer than three points is dropped.
Indexed indexed(const std::vector<Polygon>& faces) {
    Indexed result;
    for (std::size_t number = 0; number < faces.size(); ++number) {
        std::vector<std::uint32_t> indices;
        for (const Point3& point : faces.at(number)) {
            const auto found = static_cast<std::size_t>(std::ranges::distance(
                result.positions.begin(),
                std::ranges::find_if(result.positions, [&point](const Point3& each) {
                    return distance(each, point) < kCoincidence;
                })));
            if (found == result.positions.size()) {
                result.positions.push_back(point);
            } else {
                result.moved = std::max(result.moved, distance(result.positions.at(found), point));
            }
            const auto index = static_cast<std::uint32_t>(found);
            if (indices.empty() || indices.back() != index) {
                indices.push_back(index);
            }
        }
        while (indices.size() > 1 && indices.front() == indices.back()) {
            indices.pop_back();
        }
        if (indices.size() >= 3) {
            result.faces.push_back(std::move(indices));
            result.made_from.push_back(number);
        }
    }
    return result;
}

/// How far `face`'s unit normal leans along y, by Newell's method.
double lean_along_y(const Indexed& stone, const std::vector<std::uint32_t>& face) {
    Vector3 sum{.x = 0.0, .y = 0.0, .z = 0.0};
    for (std::size_t at = 0; at < face.size(); ++at) {
        const Point3& from = stone.positions.at(face.at(at));
        const Point3& to = stone.positions.at(face.at((at + 1) % face.size()));
        sum.x += (from.y - to.y) * (from.z + to.z);
        sum.y += (from.z - to.z) * (from.x + to.x);
        sum.z += (from.x - to.x) * (from.y + to.y);
    }
    return std::abs(sum.y) / std::hypot(sum.x, sum.y, sum.z);
}

/// Where in `face` the edge from `from` to `to` starts, if it has one.
std::optional<std::size_t> edge_in(const std::vector<std::uint32_t>& face, std::uint32_t from,
                                   std::uint32_t to) {
    for (std::size_t at = 0; at < face.size(); ++at) {
        if (face.at(at) == from && face.at((at + 1) % face.size()) == to) {
            return at;
        }
    }
    return std::nullopt;
}

/// `face`'s points from the one at `start`, all round.
std::vector<std::uint32_t> from_point(const std::vector<std::uint32_t>& face, std::size_t start) {
    std::vector<std::uint32_t> turned;
    turned.reserve(face.size());
    for (std::size_t at = 0; at < face.size(); ++at) {
        turned.push_back(face.at((start + at) % face.size()));
    }
    return turned;
}

/// `stone` made of the faces `kept` and only the positions three or more of
/// them share: a position two faces only share lies on a straight edge
/// between them.
void keep_corners(Indexed& stone, std::vector<std::vector<std::uint32_t>> kept) {
    std::vector<std::size_t> uses(stone.positions.size(), 0);
    for (const auto& face : kept) {
        for (const std::uint32_t index : face) {
            ++uses.at(index);
        }
    }
    constexpr std::uint32_t kUnused = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::uint32_t> renumbered(stone.positions.size(), kUnused);
    std::vector<Point3> positions;
    for (std::size_t index = 0; index < stone.positions.size(); ++index) {
        if (uses.at(index) > 2) {
            renumbered.at(index) = static_cast<std::uint32_t>(positions.size());
            positions.push_back(stone.positions.at(index));
        }
    }
    for (auto& face : kept) {
        std::vector<std::uint32_t> left;
        for (const std::uint32_t index : face) {
            if (renumbered.at(index) != kUnused) {
                left.push_back(renumbered.at(index));
            }
        }
        face = std::move(left);
    }
    stone.positions = std::move(positions);
    stone.faces = std::move(kept);
    stone.made_from.clear();
}

/// A heart's two halves, made one: every face of the half at +y that lies
/// square to the join is merged with its mirror across their shared edge,
/// and every position left on a straight edge between two faces only is
/// dropped. `first_mirrored` is the first polygon of the half at −y.
void join_halves(Indexed& stone, std::size_t first_mirrored, double length) {
    const auto on_join = [&](std::uint32_t index) {
        return std::abs(stone.positions.at(index).y) <= kOnJoin * length;
    };
    std::vector<bool> merged_away(stone.faces.size(), false);
    for (std::size_t number = 0; number < stone.faces.size(); ++number) {
        if (stone.made_from.at(number) >= first_mirrored ||
            lean_along_y(stone, stone.faces.at(number)) > kSquareToJoin) {
            continue;
        }
        const std::vector<std::uint32_t>& face = stone.faces.at(number);
        for (std::size_t at = 0; at < face.size(); ++at) {
            const std::uint32_t from = face.at(at);
            const std::uint32_t to = face.at((at + 1) % face.size());
            if (!on_join(from) || !on_join(to)) {
                continue;
            }
            for (std::size_t other = 0; other < stone.faces.size(); ++other) {
                const std::optional<std::size_t> shared = edge_in(stone.faces.at(other), to, from);
                if (other == number || merged_away.at(other) || !shared) {
                    continue;
                }
                // This face from `to` round to `from`, then the mirror's
                // points between `from` and `to`.
                std::vector<std::uint32_t> joined = from_point(face, (at + 1) % face.size());
                const std::vector<std::uint32_t> mirror =
                    from_point(stone.faces.at(other), (*shared + 1) % stone.faces.at(other).size());
                joined.insert(joined.end(), mirror.begin() + 1, mirror.end() - 1);
                stone.faces.at(number) = std::move(joined);
                merged_away.at(other) = true;
                break;
            }
            break;
        }
    }
    std::vector<std::vector<std::uint32_t>> kept;
    for (std::size_t number = 0; number < stone.faces.size(); ++number) {
        if (!merged_away.at(number)) {
            kept.push_back(std::move(stone.faces.at(number)));
        }
    }
    keep_corners(stone, std::move(kept));
}

/// A heart: its half at +y, its mirror at −y, joined on y = 0.
Indexed heart(const Fancy& fancy, double girdle, const ProportionValues& proportions) {
    const double on_join = kOnJoin * fancy.length;
    std::vector<Polygon> faces;
    for (Polygon face : fancy_brilliant(fancy, girdle, proportions, true)) {
        for (Point3& point : face) {
            if (std::abs(point.y) <= on_join) {
                point.y = 0.0;  // On the join, exactly: its mirror is itself.
            }
        }
        if (std::ranges::all_of(face, [](const Point3& point) { return point.y == 0.0; })) {
            continue;  // The join itself, inside the joined stone.
        }
        faces.push_back(std::move(face));
    }
    const std::size_t first_mirrored = faces.size();
    for (std::size_t number = 0; number < first_mirrored; ++number) {
        Polygon mirror;
        const Polygon& face = faces.at(number);
        std::ranges::transform(
            std::views::reverse(face), std::back_inserter(mirror),
            [](const Point3& point) { return Point3{.x = point.x, .y = -point.y, .z = point.z}; });
        faces.push_back(std::move(mirror));
    }
    Indexed stone = indexed(faces);
    join_halves(stone, first_mirrored, fancy.length);
    return stone;
}

// --- Step cuts ---------------------------------------------------------------

/// A step cut's crown steps, and its pavilion steps.
constexpr std::size_t kSteps = 3;
/// The steps' breaks: how much shallower, in degrees, each step is than the
/// one outside it. facets.hpp gives their sources.
using Breaks = std::array<double, kSteps - 1>;
constexpr Breaks kCrownBreaks{7.0, 7.0};
constexpr Breaks kPavilionBreaks{11.0, 7.5};
constexpr Breaks kPrincessPavilionBreaks{6.0, 6.0};
/// Each cut corner's leg along a side, as a share of the width.
constexpr double kEmeraldCorner = 0.14;
constexpr double kAsscherCorner = 0.25;
/// How far, in degrees, a princess's chevrons turn toward the corners.
constexpr double kPrincessChevronTurn = 10.0;

/// What a step cut is made with beyond its proportions.
struct StepDesign {
    /// Each cut corner's leg along a side, a share of the width; 0 for none.
    double corner;
    Breaks crown_breaks;
    Breaks pavilion_breaks;
    /// How far, in degrees, the inner pavilion steps turn toward the
    /// corners on either side of each side's middle; 0 for plain steps.
    double chevron_turn;
};

StepDesign step_design(Cut cut) noexcept {
    switch (cut) {
        case Cut::Emerald:
            return {.corner = kEmeraldCorner,
                    .crown_breaks = kCrownBreaks,
                    .pavilion_breaks = kPavilionBreaks,
                    .chevron_turn = 0.0};
        case Cut::Asscher:
            return {.corner = kAsscherCorner,
                    .crown_breaks = kCrownBreaks,
                    .pavilion_breaks = kPavilionBreaks,
                    .chevron_turn = 0.0};
        case Cut::Baguette:
            return {.corner = 0.0,
                    .crown_breaks = kCrownBreaks,
                    .pavilion_breaks = kPavilionBreaks,
                    .chevron_turn = 0.0};
        case Cut::Princess:
            return {.corner = 0.0,
                    .crown_breaks = kCrownBreaks,
                    .pavilion_breaks = kPrincessPavilionBreaks,
                    .chevron_turn = kPrincessChevronTurn};
        default:
            std::abort();  // Only these four are step cuts.
    }
}

/// The girdle of the step cut `fancy`, its corners cut `corner` widths
/// along each side; counter-clockwise from the side at +x.
Polygon2 step_outline(const Fancy& fancy, double corner) {
    const double half_length = fancy.length / 2.0;
    const double half_width = fancy.width / 2.0;
    const double cut = corner * fancy.width;
    if (cut <= 0.0) {
        return {{.x = half_length, .y = -half_width},
                {.x = half_length, .y = half_width},
                {.x = -half_length, .y = half_width},
                {.x = -half_length, .y = -half_width}};
    }
    return {
        {.x = half_length, .y = -half_width + cut},  {.x = half_length, .y = half_width - cut},
        {.x = half_length - cut, .y = half_width},   {.x = -half_length + cut, .y = half_width},
        {.x = -half_length, .y = half_width - cut},  {.x = -half_length, .y = -half_width + cut},
        {.x = -half_length + cut, .y = -half_width}, {.x = half_length - cut, .y = -half_width}};
}

/// A side of a step cut's girdle: its line, as `Line` says, and its middle.
struct Side {
    Line line;
    Point2 middle;
};

/// The sides of `outline`, counter-clockwise, each from a point to the next.
std::vector<Side> sides_of(const Polygon2& outline) {
    std::vector<Side> sides;
    sides.reserve(outline.size());
    for (std::size_t index = 0; index < outline.size(); ++index) {
        const Point2& from = outline.at(index);
        const Point2& to = outline.at((index + 1) % outline.size());
        const double run = std::hypot(to.x - from.x, to.y - from.y);
        // Outward: the direction of travel turned clockwise.
        const double normal_x = (to.y - from.y) / run;
        const double normal_y = (from.x - to.x) / run;
        const double middle_x = (from.x + to.x) / 2.0;
        const double middle_y = (from.y + to.y) / 2.0;
        sides.push_back({.line = {.normal_x = normal_x,
                                  .normal_y = normal_y,
                                  .offset = (normal_x * from.x) + (normal_y * from.y)},
                         .middle = {.x = middle_x, .y = middle_y}});
    }
    return sides;
}

/// Where the lines `inset` in from `first` and from `second` meet.
Point2 corner_inset(const Line& first, const Line& second, double inset) noexcept {
    const double determinant =
        (first.normal_x * second.normal_y) - (first.normal_y * second.normal_x);
    const double first_offset = first.offset - inset;
    const double second_offset = second.offset - inset;
    return {
        .x = ((first_offset * second.normal_y) - (second_offset * first.normal_y)) / determinant,
        .y = ((first.normal_x * second_offset) - (second.normal_x * first_offset)) / determinant};
}

/// The plane through the line `inset` in from `side`, at height `z`,
/// leaning out by `tilt` (radians from the vertical axis) along the
/// horizontal unit (`toward_x`, `toward_y`), and up (`up` 1) or down (−1).
Plane step_plane(double toward_x, double toward_y, const Point2& through, double z, double tilt,
                 double up) noexcept {
    const Vector3 normal{
        .x = std::sin(tilt) * toward_x, .y = std::sin(tilt) * toward_y, .z = up * std::cos(tilt)};
    return plane_at(normal, {.x = through.x, .y = through.y, .z = z});
}

/// The planes of the step cut `fancy` with a girdle `girdle` thick and
/// `proportions` (fractions of its width): girdle, crown steps, table,
/// pavilion steps, and a culet's flat if it has one. facets.hpp says how
/// they are laid.
std::vector<Plane> step_planes(const Fancy& fancy, double girdle,
                               const ProportionValues& proportions) {
    const StepDesign design = step_design(fancy.cut);
    const std::vector<Side> sides = sides_of(step_outline(fancy, design.corner));
    const double half_width = fancy.width / 2.0;
    const double half_girdle = girdle / 2.0;
    const auto inset_from = [](const Side& side, double inset) {
        return Point2{.x = side.middle.x - (inset * side.line.normal_x),
                      .y = side.middle.y - (inset * side.line.normal_y)};
    };

    std::vector<Plane> planes;
    // The girdle's, the crown's and the table, the pavilion's (two a side
    // in a chevron ring) and a culet's.
    planes.reserve((sides.size() * (1 + kSteps + (2 * kSteps))) + 2);
    std::ranges::transform(sides, std::back_inserter(planes), [](const Side& side) {
        return Plane{.normal = {.x = side.line.normal_x, .y = side.line.normal_y, .z = 0.0},
                     .offset = side.line.offset};
    });

    // The crown, from the girdle up to the table in steps of equal width.
    const double crown_run = half_width * (1.0 - proportions.table) / static_cast<double>(kSteps);
    double z = half_girdle;
    double angle = proportions.crown_angle.value();
    for (std::size_t step = 0; step < kSteps; ++step) {
        if (step > 0) {
            angle -= design.crown_breaks.at(step - 1);
        }
        const double tilt = radians(angle);
        const double inset = crown_run * static_cast<double>(step);
        std::ranges::transform(sides, std::back_inserter(planes), [&](const Side& side) {
            return step_plane(side.line.normal_x, side.line.normal_y, inset_from(side, inset), z,
                              tilt, 1.0);
        });
        z += crown_run * std::tan(tilt);
    }
    planes.push_back({.normal = {.x = 0.0, .y = 0.0, .z = 1.0}, .offset = z});

    // The pavilion, from the girdle down to the keel, half the width in, in
    // steps of equal width; a princess's inner steps as chevrons.
    const double pavilion_run = half_width / static_cast<double>(kSteps);
    z = -half_girdle;
    angle = proportions.pavilion_angle.value();
    double fall = 0.0;  // How far the last step falls for each millimetre in.
    for (std::size_t step = 0; step < kSteps; ++step) {
        if (step > 0) {
            angle -= design.pavilion_breaks.at(step - 1);
        }
        const double tilt = radians(angle);
        const double inset = pavilion_run * static_cast<double>(step);
        const bool chevron = design.chevron_turn > 0.0 && step > 0;
        const double turn = chevron ? radians(design.chevron_turn) : 0.0;
        for (std::size_t index = 0; index < sides.size(); ++index) {
            const Side& side = sides.at(index);
            if (!chevron) {
                planes.push_back(step_plane(side.line.normal_x, side.line.normal_y,
                                            inset_from(side, inset), z, tilt, -1.0));
                continue;
            }
            // Turned toward the corner at either end of the side (along the
            // side, counter-clockwise, is its normal turned anticlockwise),
            // and through the ring's corner there: so it meets the ring's
            // corner as a plain step would, and stands farther out toward
            // the side's middle, where the step outside it may reach past it
            // (the outer ring's do, facets.hpp); the girdle by the corners
            // stays whole.
            const Side& before = sides.at((index + sides.size() - 1) % sides.size());
            const Side& after = sides.at((index + 1) % sides.size());
            for (const auto& [towards, neighbour] :
                 {std::pair{1.0, &after}, std::pair{-1.0, &before}}) {
                const double toward_x = (std::cos(turn) * side.line.normal_x) -
                                        (towards * std::sin(turn) * side.line.normal_y);
                const double toward_y = (std::cos(turn) * side.line.normal_y) +
                                        (towards * std::sin(turn) * side.line.normal_x);
                planes.push_back(step_plane(toward_x, toward_y,
                                            corner_inset(side.line, neighbour->line, inset), z,
                                            tilt, -1.0));
            }
        }
        // How far the step falls from one ring's corner to the next's, for
        // each millimetre the ring is in: a turned step leans along both
        // sides of the corner (a princess's sides are square to each other).
        fall = std::tan(tilt) * (std::cos(turn) + std::sin(turn));
        z -= pavilion_run * fall;
    }
    if (proportions.culet > 0.0) {
        // The keel's flat, `culet` widths across: where the last step is
        // half that in from the keel.
        const double flat = z + (proportions.culet * half_width * fall);
        planes.push_back({.normal = {.x = 0.0, .y = 0.0, .z = -1.0}, .offset = -flat});
    }
    return planes;
}

/// The faces of the step cut `fancy`, in its local frame.
std::vector<Polygon> step_cut(const Fancy& fancy, double girdle,
                              const ProportionValues& proportions) {
    const double reach = fancy.length / 2.0;
    const double half_width = fancy.width / 2.0;
    // The outermost steps are the steepest: no step reaches past these.
    const double depth =
        (girdle / 2.0) + (half_width * std::tan(radians(proportions.pavilion_angle.value())));
    const double height =
        (girdle / 2.0) + (half_width * std::tan(radians(proportions.crown_angle.value())));
    std::vector<Polygon> faces = box(kBoxReach * reach, -depth - reach, height + reach);
    for (const Plane& plane : step_planes(fancy, girdle, proportions)) {
        clip(faces, plane, kOnPlane * fancy.length);
    }
    return faces;
}

// --- Cabochons ---------------------------------------------------------------

/// Points on a cabochon's base, as on a round brilliant's girdle.
constexpr std::size_t kBasePoints = kGirdleFacets;

/// `kBasePoints` points on the ellipse `fancy.length` long along x and
/// `fancy.width` wide, counter-clockwise from +x.
Polygon2 base_outline(const Fancy& fancy) {
    const double half_length = fancy.length / 2.0;
    const double half_width = fancy.width / 2.0;
    Polygon2 points;
    points.reserve(kBasePoints);
    for (std::size_t index = 0; index < kBasePoints; ++index) {
        const double angle =
            2.0 * kPi * static_cast<double>(index) / static_cast<double>(kBasePoints);
        points.push_back({.x = half_length * std::cos(angle), .y = half_width * std::sin(angle)});
    }
    return points;
}

/// A spherical cap's volume is π h (kCapBaseTerms a² + h²) over
/// kCapVolumeDivisor, for a base a across from its middle and h high.
constexpr double kCapBaseTerms = 3.0;
constexpr double kCapVolumeDivisor = 6.0;

/// A gem less than this longer than wide, in millimetres, is cut as long as
/// it is wide: its pavilion would end in a keel too short for its two ends
/// to stay apart.
constexpr double kLeastKeel = 1e-5;

Fancy fancy_of(const Gem& gem) noexcept {
    const double longer = gem.size().length().value();
    const double width = gem.size().width().value();
    return {
        .cut = gem.cut(), .length = longer - width < kLeastKeel ? width : longer, .width = width};
}

/// A culet narrower than this, in millimetres, is a point: its sides would
/// be too short to stay apart from each other.
constexpr double kLeastCulet = 2e-5;
/// How far, against the length, a stone's points may be moved to make them
/// one with their neighbours and its faces still lie in their planes.
constexpr double kMovedAtMost = 1e-10;
/// How many times a stone is cut again when they were moved farther, and
/// the step its table, its star, its lower halves and its culet are made
/// smaller by each time: hundredths of what a jeweller reads them to. Unlike
/// steps, or corners that all follow them would stay as near. Where the
/// mains meet follows none of them, all being as steep, but the outline
/// alone: a fancy brilliant's are also turned (`Fancy::turn`).
constexpr std::size_t kCutsAgain = 8;
constexpr double kTableStep = 1e-4;
constexpr double kTurnStep = 1e-4;
constexpr double kStarStep = 2e-4;
constexpr double kLowerHalfStep = 3e-4;
constexpr double kCuletStep = 5e-4;

/// `gem`, which is no cabochon, cut with `proportions` in its local frame, a
/// fancy brilliant's mains turned by `turn` (`Fancy::turn`).
Indexed cut_stone(const Gem& gem, const ProportionValues& proportions, double turn) {
    const double girdle = gem.girdle_thickness().value();
    Fancy fancy = fancy_of(gem);
    fancy.turn = turn;
    if (family(gem.cut()) == CutFamily::Step) {
        return indexed(step_cut(fancy, girdle, proportions));
    }
    if (gem.cut() == Cut::RoundBrilliant) {
        return indexed(round_brilliant(fancy.width, girdle, proportions));
    }
    return gem.cut() == Cut::Heart ? heart(fancy, girdle, proportions)
                                   : indexed(fancy_brilliant(fancy, girdle, proportions, false));
}

}  // namespace

std::optional<Dome> dome(const Gem& gem) noexcept {
    if (family(gem.cut()) != CutFamily::Cabochon) {
        return std::nullopt;
    }
    const double width = gem.size().width().value();
    const double base = width / 2.0;
    const double height =
        base * std::tan(radians(gem.proportions().values().crown_angle.value()) / 2.0);
    const double radius = ((base * base) + (height * height)) / (2.0 * height);
    return Dome{
        .length = gem.size().length().value(), .width = width, .height = height, .radius = radius};
}

Outline girdle_outline(const Gem& gem) {
    const Fancy fancy = fancy_of(gem);
    switch (family(fancy.cut)) {
        case CutFamily::Step:
            return {.points = step_outline(fancy, step_design(fancy.cut).corner)};
        case CutFamily::Cabochon:
            return {.points = base_outline(fancy)};
        case CutFamily::Brilliant:
            break;
    }
    const bool is_heart = fancy.cut == Cut::Heart;
    const Layout layout = fancy.cut == Cut::RoundBrilliant ? Layout{} : layout_of(fancy);
    Polygon2 polygon = girdle_polygon(fancy, girdle_tangents(fancy, layout));
    if (!is_heart) {
        return {.points = std::move(polygon)};
    }
    // The half at +y, from its point round to its cleft, then its mirror.
    const double on_join = kOnJoin * fancy.length;
    for (Point2& point : polygon) {
        if (std::abs(point.y) <= on_join) {
            point.y = 0.0;
        }
    }
    const auto start = static_cast<std::size_t>(std::ranges::distance(
        polygon.begin(), std::ranges::find_if(polygon, [](const Point2& point) {
            return point.y == 0.0 && point.x > 0.0;
        })));
    Polygon2 upper;
    for (std::size_t at = 0; at < polygon.size(); ++at) {
        const Point2& point = polygon.at((start + at) % polygon.size());
        upper.push_back(point);
        if (at > 0 && point.y == 0.0) {
            break;  // The cleft.
        }
    }
    Polygon2 whole = upper;
    for (std::size_t at = upper.size() - 2; at > 0; --at) {
        whole.push_back({.x = upper.at(at).x, .y = -upper.at(at).y});
    }
    return {.points = without_straight_points(whole, fancy.length)};
}

Polyhedron facets(const Gem& gem) {
    if (family(gem.cut()) == CutFamily::Cabochon) {
        return {};  // No facets: `dome` describes it.
    }
    ProportionValues proportions = gem.proportions().values();
    if (proportions.culet * gem.size().width().value() < kLeastCulet) {
        proportions.culet = 0.0;
    }
    // Corners that nearly but not quite coincide are made one, which moves
    // faces off their planes: such a stone is cut again a hair otherwise,
    // until none has to be. Should none of them do, it is the one asked for,
    // and not whichever a rounding favours: a file keeps its solid, and
    // another machine must make the same.
    const double at_most = kMovedAtMost * gem.size().length().value();
    Indexed stone = cut_stone(gem, proportions, 0.0);
    for (std::size_t again = 1; again <= kCutsAgain && stone.moved > at_most; ++again) {
        const auto steps = static_cast<double>(again);
        ProportionValues nudged = proportions;
        nudged.table *= 1.0 - (kTableStep * steps);
        nudged.star *= 1.0 - (kStarStep * steps);
        nudged.lower_half *= 1.0 - (kLowerHalfStep * steps);
        nudged.culet *= 1.0 - (kCuletStep * steps);
        if (Indexed other = cut_stone(gem, nudged, kTurnStep * steps); other.moved <= at_most) {
            stone = std::move(other);
        }
    }

    Polyhedron result;
    result.faces = std::move(stone.faces);
    result.positions.reserve(stone.positions.size());
    for (const Point3& point : stone.positions) {
        result.positions.push_back(gem.frame().place(point));
    }
    return result;
}

double volume(const Polyhedron& polyhedron) noexcept {
    const std::size_t count = polyhedron.positions.size();
    const bool indexed = std::ranges::all_of(polyhedron.faces, [count](const auto& face) {
        return std::ranges::all_of(face, [count](std::uint32_t index) { return index < count; });
    });
    if (!indexed) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    double sum = 0.0;
    for (const std::vector<std::uint32_t>& face : polyhedron.faces) {
        if (face.size() < 3) {
            continue;  // Encloses nothing.
        }
        const Point3& first = polyhedron.positions.at(face.front());
        const Vector3 apex{.x = first.x, .y = first.y, .z = first.z};
        for (std::size_t index = 1; index + 1 < face.size(); ++index) {
            const Point3& second = polyhedron.positions.at(face.at(index));
            const Point3& third = polyhedron.positions.at(face.at(index + 1));
            sum += dot(apex, cross(Vector3{.x = second.x, .y = second.y, .z = second.z},
                                   Vector3{.x = third.x, .y = third.y, .z = third.z}));
        }
    }
    return sum / kTetrahedronPerTripleProduct;
}

double volume(const Gem& gem) {
    if (const std::optional<Dome> cap = dome(gem)) {
        const double base = cap->width / 2.0;
        return kPi * cap->height * ((kCapBaseTerms * base * base) + (cap->height * cap->height)) /
               kCapVolumeDivisor * (cap->length / cap->width);
    }
    return volume(facets(gem));
}

Carats estimate_carat(const Gem& gem) {
    return Carats{volume(gem) * facts(gem.material()).specific_gravity /
                  kCubicMillimetresPerCubicCentimetre * kCaratsPerGram};
}

}  // namespace lilivy::core
