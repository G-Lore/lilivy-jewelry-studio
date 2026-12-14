// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <numeric>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace lilivy::core {

namespace {

/// The edges of `mesh`'s triangles, by index, the lower one first, sorted:
/// a run of equal edges is one edge shared by that many triangles. A
/// triangle that repeats an index has no area, and its edges are not edges:
/// one would join a position to itself, and the other two would cancel each
/// other and hide a border lying along them.
std::vector<MeshEdge> sorted_edges(const Mesh& mesh) {
    std::vector<MeshEdge> edges;
    edges.reserve(mesh.triangles.size() * 3);
    for (const auto& [a, b, c] : mesh.triangles) {
        if (a == b || b == c || c == a) {
            continue;
        }
        for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}}) {
            edges.push_back({std::min(from, to), std::max(from, to)});
        }
    }
    std::ranges::sort(edges);
    return edges;
}

/// Calls `visit(edge, count)` for each distinct edge of `sorted`, with the
/// number of triangles that share it.
template <typename Visit>
void for_each_run(const std::vector<MeshEdge>& sorted, const Visit& visit) {
    for (std::size_t first = 0; first < sorted.size();) {
        std::size_t next = first + 1;
        while (next < sorted.size() && sorted.at(next) == sorted.at(first)) {
            ++next;
        }
        std::invoke(visit, sorted.at(first), next - first);
        first = next;
    }
}

/// A cell of the grid `weld` sorts positions into, by its corner's
/// coordinates over the cell's side; or, welding only equal positions, the
/// position itself.
using Cell = std::array<double, 3>;

struct CellHash {
    std::size_t operator()(const Cell& cell) const noexcept {
        constexpr std::size_t kPrime = 1'000'003;
        return std::accumulate(cell.begin(), cell.end(), std::size_t{0},
                               [](std::size_t hash, double coordinate) {
                                   return (hash * kPrime) ^ std::hash<double>{}(coordinate);
                               });
    }
};

bool is_finite(const Point3& point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

double distance_squared(const Point3& a, const Point3& b) noexcept {
    const double x = a.x - b.x;
    const double y = a.y - b.y;
    const double z = a.z - b.z;
    return (x * x) + (y * y) + (z * z);
}

/// The positions `weld` has kept, sorted into cells whose side is the
/// tolerance, so that a kept position within the tolerance of a point lies
/// in the point's cell or one of the 26 around it. Without a tolerance, a
/// cell is one position, and only equal positions meet in it.
class WeldGrid {
public:
    explicit WeldGrid(double tolerance) noexcept
        : by_distance_{std::isfinite(tolerance) && tolerance > 0.0},
          tolerance_{tolerance},
          reach_{by_distance_ ? tolerance * tolerance : 0.0} {}

    /// The first kept position (the lowest index) within the tolerance of
    /// `point`, if any; `kept` holds the positions the indices name.
    [[nodiscard]] std::optional<std::uint32_t> first_within(const Point3& point,
                                                            const std::vector<Point3>& kept) const {
        const Cell home = cell_of(point);
        const int span = by_distance_ ? 1 : 0;
        std::optional<std::uint32_t> found;
        for (int dx = -span; dx <= span; ++dx) {
            for (int dy = -span; dy <= span; ++dy) {
                for (int dz = -span; dz <= span; ++dz) {
                    const Cell near{home.at(0) + dx, home.at(1) + dy, home.at(2) + dz};
                    found = first_in(near, point, kept, found);
                }
            }
        }
        return found;
    }

    void add(const Point3& point, std::uint32_t index) { cells_[cell_of(point)].push_back(index); }

private:
    /// `found`, or a lower index in `cell` within the tolerance of `point`.
    [[nodiscard]] std::optional<std::uint32_t> first_in(const Cell& cell, const Point3& point,
                                                        const std::vector<Point3>& kept,
                                                        std::optional<std::uint32_t> found) const {
        const auto bucket = cells_.find(cell);
        if (bucket == cells_.end()) {
            return found;
        }
        // A cell holds its indices in the order they were kept, lowest
        // first, so the first within reach is the cell's lowest.
        const auto near = std::ranges::find_if(bucket->second, [&](std::uint32_t index) {
            return distance_squared(kept.at(index), point) <= reach_;
        });
        if (near == bucket->second.end() || (found && *found < *near)) {
            return found;
        }
        return *near;
    }

    /// Adding 0.0 makes a -0.0 +0.0, which compares equal and must hash so.
    [[nodiscard]] Cell cell_of(const Point3& point) const noexcept {
        if (!by_distance_) {
            return {point.x + 0.0, point.y + 0.0, point.z + 0.0};
        }
        return {std::floor(point.x / tolerance_) + 0.0, std::floor(point.y / tolerance_) + 0.0,
                std::floor(point.z / tolerance_) + 0.0};
    }

    bool by_distance_;
    double tolerance_;
    double reach_;
    std::unordered_map<Cell, std::vector<std::uint32_t>, CellHash> cells_;
};

/// `triangle` with its corners as `kept_as` maps them, or nothing for one
/// that names a position the mesh does not have or whose corners joined.
std::optional<std::array<std::uint32_t, 3>> rejoined(const std::array<std::uint32_t, 3>& triangle,
                                                     const std::vector<std::uint32_t>& kept_as) {
    const auto& [a, b, c] = triangle;
    if (a >= kept_as.size() || b >= kept_as.size() || c >= kept_as.size()) {
        return std::nullopt;
    }
    const std::array joined{kept_as.at(a), kept_as.at(b), kept_as.at(c)};
    if (joined.at(0) == joined.at(1) || joined.at(1) == joined.at(2) ||
        joined.at(2) == joined.at(0)) {
        return std::nullopt;
    }
    return joined;
}

/// p · (q × r) is six times the signed volume of the tetrahedron p, q, r
/// makes with the origin.
constexpr double kTripleProductPerVolume = 6.0;

}  // namespace

std::optional<Aabb> bounds(const Mesh& mesh) noexcept {
    if (mesh.positions.empty()) {
        return std::nullopt;
    }
    Aabb box{.min = mesh.positions.front(), .max = mesh.positions.front()};
    for (const Point3& point : mesh.positions) {
        box.min.x = std::min(box.min.x, point.x);
        box.min.y = std::min(box.min.y, point.y);
        box.min.z = std::min(box.min.z, point.z);
        box.max.x = std::max(box.max.x, point.x);
        box.max.y = std::max(box.max.y, point.y);
        box.max.z = std::max(box.max.z, point.z);
    }
    return box;
}

std::vector<MeshEdge> boundary_edges(const Mesh& mesh) {
    std::vector<MeshEdge> boundary;
    for_each_run(sorted_edges(mesh), [&boundary](const MeshEdge& edge, std::size_t count) {
        if (count == 1) {
            boundary.push_back(edge);
        }
    });
    return boundary;
}

Mesh weld(const Mesh& mesh, double tolerance) {
    WeldGrid grid{tolerance};
    Mesh welded;
    std::vector<std::uint32_t> kept_as;
    kept_as.reserve(mesh.positions.size());
    for (const Point3& point : mesh.positions) {
        const std::optional<std::uint32_t> found =
            is_finite(point) ? grid.first_within(point, welded.positions) : std::nullopt;
        if (found) {
            kept_as.push_back(*found);
            continue;
        }
        welded.positions.push_back(point);
        const auto kept = static_cast<std::uint32_t>(welded.positions.size() - 1);
        if (is_finite(point)) {
            grid.add(point, kept);
        }
        kept_as.push_back(kept);
    }

    welded.triangles.reserve(mesh.triangles.size());
    for (const auto& triangle : mesh.triangles) {
        if (const auto joined = rejoined(triangle, kept_as)) {
            welded.triangles.push_back(*joined);
        }
    }
    return welded;
}

MeshClosure mesh_closure(const Mesh& mesh) {
    MeshClosure closure;
    for_each_run(sorted_edges(mesh), [&closure](const MeshEdge& /*edge*/, std::size_t count) {
        if (count == 1) {
            ++closure.boundary_edges;
        } else if (count > 2) {
            ++closure.non_manifold_edges;
        }
    });
    return closure;
}

double volume(const Mesh& mesh) noexcept {
    double sum = 0.0;
    for (const auto& [a, b, c] : mesh.triangles) {
        const std::size_t count = mesh.positions.size();
        if (a >= count || b >= count || c >= count) {
            return std::numeric_limits<double>::quiet_NaN();
        }
        const Point3& p = mesh.positions.at(a);
        const Point3& q = mesh.positions.at(b);
        const Point3& r = mesh.positions.at(c);
        // p · (q × r): six times the signed volume of the tetrahedron with
        // the origin.
        sum += (p.x * ((q.y * r.z) - (q.z * r.y))) + (p.y * ((q.z * r.x) - (q.x * r.z))) +
               (p.z * ((q.x * r.y) - (q.y * r.x)));
    }
    return sum / kTripleProductPerVolume;
}

}  // namespace lilivy::core
