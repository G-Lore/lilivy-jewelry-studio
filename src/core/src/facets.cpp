// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/facets.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numbers>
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

/// The plane through three points, facing away from the local origin,
/// which every gem holds inside.
Plane plane_through(const Point3& first, const Point3& second, const Point3& third) noexcept {
    Vector3 normal = unit(cross(between(first, second), between(first, third)));
    if (dot(normal, first) < 0.0) {
        normal = {.x = -normal.x, .y = -normal.y, .z = -normal.z};
    }
    return plane_at(normal, first);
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

/// `points` less any within `kCoincidence` of one kept before it.
Polygon distinct(const Polygon& points) {
    Polygon kept;
    for (const Point3& point : points) {
        if (std::ranges::none_of(kept, [&point](const Point3& each) {
                return distance(each, point) < kCoincidence;
            })) {
            kept.push_back(point);
        }
    }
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
    const Polygon rim = distinct(cap);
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

}  // namespace

Polyhedron facets(const Gem& gem) {
    std::vector<Polygon> faces;
    switch (gem.cut()) {
        case Cut::RoundBrilliant:
            faces = round_brilliant(gem.size().width().value(), gem.girdle_thickness().value(),
                                    gem.proportions().values());
            break;
        case Cut::Oval:
        case Cut::Pear:
        case Cut::Marquise:
        case Cut::Cushion:
        case Cut::Heart:
        case Cut::Emerald:
        case Cut::Asscher:
        case Cut::Baguette:
        case Cut::Princess:
        case Cut::RoundCabochon:
        case Cut::OvalCabochon:
            std::abort();  // Gem::make refuses every cut it cannot build.
    }

    // One position per point, within kCoincidence; each face by index.
    std::vector<Point3> local;
    Polyhedron result;
    for (const Polygon& face : faces) {
        std::vector<std::uint32_t> indices;
        for (const Point3& point : face) {
            const auto found = static_cast<std::size_t>(std::ranges::distance(
                local.begin(), std::ranges::find_if(local, [&point](const Point3& each) {
                    return distance(each, point) < kCoincidence;
                })));
            if (found == local.size()) {
                local.push_back(point);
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
        }
    }
    result.positions.reserve(local.size());
    for (const Point3& point : local) {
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

Carats estimate_carat(const Gem& gem) {
    return Carats{volume(facets(gem)) * facts(gem.material()).specific_gravity /
                  kCubicMillimetresPerCubicCentimetre * kCaratsPerGram};
}

}  // namespace lilivy::core
