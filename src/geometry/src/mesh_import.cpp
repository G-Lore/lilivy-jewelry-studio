// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/mesh_import.hpp"

#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <ShapeFix_Solid.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Shell.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <iterator>
#include <limits>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "make_handle.hpp"
#include "manifold_mesh.hpp"
#include "mesh_rims.hpp"
#include "mesh_winding.hpp"
#include "polyhedron_solid.hpp"
#include "progress.hpp"
#include "valid.hpp"

namespace lilivy::geometry {

namespace {

using Triangle = std::array<std::uint32_t, 3>;
/// A shell of a mesh: the indices of its triangles, in the mesh's order.
using Shell = std::vector<std::uint32_t>;

/// An error about the mesh `source` names: the name, then `what`.
std::unexpected<GeometryError> mesh_error(const core::Message& source, GeometryErrorKind kind,
                                          const core::Message& what) {
    return detail::fail(kind, core::marked("Message", "%1: %2"), source, what);
}

/// As above, `what` being `text` with `values` in its places.
template <typename... Values>
std::unexpected<GeometryError> mesh_error(const core::Message& source, GeometryErrorKind kind,
                                          core::TextFor<sizeof...(Values)> text,
                                          const Values&... values) {
    return mesh_error(source, kind, core::Message{text, values...});
}

std::unexpected<GeometryError> cancelled(const core::Message& source) {
    return detail::fail(GeometryErrorKind::Cancelled,
                        core::marked("Message", "the import of %1 was cancelled"), source);
}

gp_Pnt to_pnt(const core::Point3& point) { return {point.x, point.y, point.z}; }

/// Whether the triangle `a`, `b`, `c` has three points for corners, not
/// two or a line: its longest side and its height over that side (twice
/// its area over that side) are each at least the tolerance.
bool has_area(const gp_Pnt& a, const gp_Pnt& b, const gp_Pnt& c) {
    const double tolerance = kModelingTolerance.value();
    const double longest = std::max({a.Distance(b), b.Distance(c), c.Distance(a)});
    const double twice_area = gp_Vec{a, b}.Crossed(gp_Vec{a, c}).Magnitude();
    return longest >= tolerance && twice_area >= tolerance * longest;
}

/// `welded` with the triangles that have no area left out, and each that
/// another before it has, in any corner order, wound either way: a copy of
/// a triangle would make an edge of three or four.
core::Mesh kept_triangles(core::Mesh welded) {
    std::set<Triangle> seen;
    std::vector<Triangle> kept;
    kept.reserve(welded.triangles.size());
    for (const Triangle& triangle : welded.triangles) {
        const auto& [a, b, c] = triangle;
        if (!has_area(to_pnt(welded.positions.at(a)), to_pnt(welded.positions.at(b)),
                      to_pnt(welded.positions.at(c)))) {
            continue;
        }
        Triangle sorted = triangle;
        std::ranges::sort(sorted);
        if (seen.insert(sorted).second) {
            kept.push_back(triangle);
        }
    }
    welded.triangles = std::move(kept);
    return welded;
}

/// The root of `index` in `parents`, a forest of the triangles, halving
/// the path on the way.
std::uint32_t root_of(std::vector<std::uint32_t>& parents, std::uint32_t index) {
    while (parents.at(index) != index) {
        parents.at(index) = parents.at(parents.at(index));
        index = parents.at(index);
    }
    return index;
}

/// The shells of `mesh`: its triangles, grouped where they share an edge,
/// in the order of each shell's first triangle.
std::vector<Shell> shells_of(const core::Mesh& mesh) {
    std::vector<std::uint32_t> parents(mesh.triangles.size());
    std::ranges::iota(parents, std::uint32_t{0});
    // Every edge with the triangle it comes from: sorted, equal edges are
    // next to each other, and their triangles join.
    std::vector<std::pair<core::MeshEdge, std::uint32_t>> edges;
    edges.reserve(mesh.triangles.size() * 3);
    for (std::uint32_t number = 0; number < mesh.triangles.size(); ++number) {
        const auto& [a, b, c] = mesh.triangles[number];
        for (const auto& [from, to] : {std::pair{a, b}, std::pair{b, c}, std::pair{c, a}}) {
            edges.emplace_back(core::MeshEdge{std::min(from, to), std::max(from, to)}, number);
        }
    }
    std::ranges::sort(edges);
    for (std::size_t at = 1; at < edges.size(); ++at) {
        if (edges[at].first == edges[at - 1].first) {
            const std::uint32_t one = root_of(parents, edges[at].second);
            const std::uint32_t other = root_of(parents, edges[at - 1].second);
            parents.at(std::max(one, other)) = std::min(one, other);
        }
    }
    std::vector<Shell> shells;
    std::vector<std::size_t> shell_of_root(mesh.triangles.size(), 0);
    for (std::uint32_t number = 0; number < mesh.triangles.size(); ++number) {
        const std::uint32_t root = root_of(parents, number);
        if (root == number) {
            shell_of_root.at(root) = shells.size();
            shells.emplace_back();
        }
        shells.at(shell_of_root.at(root)).push_back(number);
    }
    return shells;
}

/// The triangles `shell` names of `mesh`, as a mesh of their own: only the
/// positions they use, in the order first used.
core::Mesh mesh_of(const core::Mesh& mesh, const Shell& shell) {
    constexpr std::uint32_t kUnused = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::uint32_t> local(mesh.positions.size(), kUnused);
    core::Mesh own;
    own.triangles.reserve(shell.size());
    for (const std::uint32_t number : shell) {
        Triangle triangle = mesh.triangles.at(number);
        for (std::uint32_t& corner : triangle) {
            if (local.at(corner) == kUnused) {
                local.at(corner) = static_cast<std::uint32_t>(own.positions.size());
                own.positions.push_back(mesh.positions.at(corner));
            }
            corner = local.at(corner);
        }
        own.triangles.push_back(triangle);
    }
    return own;
}

/// The area of `shell`'s triangles, in square millimetres.
double area_of(const core::Mesh& mesh, const Shell& shell) {
    double twice = 0.0;
    for (const std::uint32_t number : shell) {
        const auto& [a, b, c] = mesh.triangles.at(number);
        const gp_Pnt corner = to_pnt(mesh.positions.at(a));
        twice += gp_Vec{corner, to_pnt(mesh.positions.at(b))}
                     .Crossed(gp_Vec{corner, to_pnt(mesh.positions.at(c))})
                     .Magnitude();
    }
    constexpr double kHalf = 0.5;
    return twice * kHalf;
}

/// The smallest box around `shell`'s positions.
core::Aabb box_of(const core::Mesh& mesh, const Shell& shell) {
    const core::Point3 first = mesh.positions.at(mesh.triangles.at(shell.front())[0]);
    core::Aabb box{.min = first, .max = first};
    for (const std::uint32_t number : shell) {
        for (const std::uint32_t corner : mesh.triangles.at(number)) {
            const core::Point3& point = mesh.positions.at(corner);
            box.min = {.x = std::min(box.min.x, point.x),
                       .y = std::min(box.min.y, point.y),
                       .z = std::min(box.min.z, point.z)};
            box.max = {.x = std::max(box.max.x, point.x),
                       .y = std::max(box.max.y, point.y),
                       .z = std::max(box.max.z, point.z)};
        }
    }
    return box;
}

/// A point just inside the shell of `mesh`'s triangle `number`, whose
/// signed volume is `volume`: the triangle's centroid, moved the tolerance
/// away from it into the shell. Off the triangle, it is off any surface
/// the triangle lies on, such as the floor of a cavity a part rests on.
gp_Pnt sample_in(const core::Mesh& mesh, std::uint32_t number, double volume) {
    const auto& [a, b, c] = mesh.triangles.at(number);
    const gp_Pnt p = to_pnt(mesh.positions.at(a));
    const gp_Pnt q = to_pnt(mesh.positions.at(b));
    const gp_Pnt r = to_pnt(mesh.positions.at(c));
    constexpr double kCorners = 3.0;
    const gp_Pnt centroid{(p.X() + q.X() + r.X()) / kCorners, (p.Y() + q.Y() + r.Y()) / kCorners,
                          (p.Z() + q.Z() + r.Z()) / kCorners};
    // Kept triangles have an area, so the normal has a length.
    const gp_Vec normal = gp_Vec{p, q}.Crossed(gp_Vec{p, r});
    // The right-hand normal points out of a shell wound outward.
    const double away = (volume >= 0.0 ? -1.0 : 1.0) * kModelingTolerance.value();
    return centroid.Translated(normal.Normalized() * away);
}

/// Whether the box `inner` lies within `outer`, give or take the tolerance.
bool box_within(const core::Aabb& inner, const core::Aabb& outer) {
    const double tolerance = kModelingTolerance.value();
    return inner.min.x >= outer.min.x - tolerance && inner.min.y >= outer.min.y - tolerance &&
           inner.min.z >= outer.min.z - tolerance && inner.max.x <= outer.max.x + tolerance &&
           inner.max.y <= outer.max.y + tolerance && inner.max.z <= outer.max.z + tolerance;
}

/// A closed shell of a mesh, with what nesting it needs of it.
struct ShellFacts {
    double volume = 0.0;  ///< Signed: below 0 for a shell wound inward.
    core::Aabb box;
};

/// Whether `shell` lies inside `around`, another closed shell of `mesh`,
/// wound either way, which `winding` is of: its box within the other's, and the other winding
/// around each of its samples, points just inside up to `kSamples` of its
/// triangles spread over it (`sample_in`). One point is not enough: a body that crosses
/// a shell's wall has points on both sides of it.
bool inside(const core::Mesh& mesh, const Shell& shell, const ShellFacts& facts,
            const detail::WindingNumber& winding) {
    constexpr std::size_t kSamples = 8;
    constexpr double kInside = 0.5;
    const std::size_t samples = std::min(kSamples, shell.size());
    for (std::size_t sample = 0; sample < samples; ++sample) {
        const gp_Pnt point =
            sample_in(mesh, shell.at(sample * shell.size() / samples), facts.volume);
        if (std::abs(winding.at(point)) <= kInside) {
            return false;
        }
    }
    return true;
}

/// Which closed shells of a mesh lie inside which. What is asked of a shell
/// is kept, as a large part may hold many.
class Nesting {
public:
    Nesting(const core::Mesh& mesh, std::span<const Shell> shells)
        : mesh_{mesh}, shells_{shells}, windings_(shells.size()) {
        facts_.reserve(shells.size());
        std::ranges::transform(shells, std::back_inserter(facts_), [&mesh](const Shell& shell) {
            return ShellFacts{.volume = core::volume(mesh_of(mesh, shell)),
                              .box = box_of(mesh, shell)};
        });
    }

    /// The signed volume of shell `index`: below 0 for one wound inward.
    [[nodiscard]] double volume(std::size_t index) const { return facts_[index].volume; }

    /// Whether shell `index` lies inside shell `other`, which encloses more.
    [[nodiscard]] bool holds(std::size_t other, std::size_t index) {
        if (std::abs(volume(other)) <= std::abs(volume(index)) ||
            !box_within(facts_[index].box, facts_[other].box)) {
            return false;
        }
        std::optional<detail::WindingNumber>& winding = windings_[other];
        if (!winding.has_value()) {
            winding.emplace(mesh_.get(), shells_[other]);
        }
        return inside(mesh_.get(), shells_[index], facts_[index], *winding);
    }

private:
    std::reference_wrapper<const core::Mesh> mesh_;
    std::span<const Shell> shells_;
    std::vector<ShellFacts> facts_;
    std::vector<std::optional<detail::WindingNumber>> windings_;
};

/// The bodies of `shells`: one for each that is `outward`, its outside first,
/// then its cavities, the shells not outward that `cavity_of` says are its.
std::vector<detail::MeshBody> bodies_from(const std::vector<Shell>& shells,
                                          const std::vector<bool>& outward,
                                          const std::vector<std::size_t>& cavity_of) {
    std::vector<detail::MeshBody> bodies;
    std::vector<std::size_t> body_of(shells.size(), 0);
    for (std::size_t index = 0; index < shells.size(); ++index) {
        if (outward[index]) {
            body_of[index] = bodies.size();
            bodies.push_back(detail::MeshBody{.shells = {shells[index]}, .closed = true});
        }
    }
    for (std::size_t index = 0; index < shells.size(); ++index) {
        if (!outward[index]) {
            bodies.at(body_of.at(cavity_of.at(index))).shells.push_back(shells[index]);
        }
    }
    return bodies;
}

/// The bodies the closed shells of `mesh` bound, by how they nest: each
/// shell is inside the smallest shell around it (as `inside` tells), if
/// any, and takes the turn of that shell. Then a shell facing inward just
/// inside one facing outward is a cavity of that one's body; any other
/// shell is the outside of a body of its own, and if it faces inward the
/// part is taken as inside out there: it and every shell within it are
/// turned over, in `mesh`, as sewing turned a shell.
/// None once `interrupt` is stopped.
std::optional<std::vector<detail::MeshBody>> bodies_of(core::Mesh& mesh,
                                                       const std::vector<Shell>& shells,
                                                       const Interrupt& interrupt) {
    Nesting nesting{mesh, shells};
    // Largest first: a shell can only be inside one that encloses more.
    std::vector<std::size_t> order(shells.size());
    std::ranges::iota(order, std::size_t{0});
    std::ranges::stable_sort(order, std::greater{}, [&nesting](std::size_t index) {
        return std::abs(nesting.volume(index));
    });
    std::vector<std::optional<std::size_t>> around(shells.size());
    std::vector<bool> outward(shells.size(), false);
    std::vector<bool> turned(shells.size(), false);
    // The shell around each that has one: for a cavity, its body's outside.
    std::vector<std::size_t> cavity_of(shells.size(), 0);
    for (std::size_t at = 0; at < order.size(); ++at) {
        if (interrupt.stopped()) {
            return std::nullopt;
        }
        const std::size_t index = order[at];
        // Nearer in the order is smaller: the first found is the smallest.
        for (std::size_t before = at; before-- > 0;) {
            const std::size_t other = order[before];
            if (nesting.holds(other, index)) {
                around[index] = other;
                break;
            }
        }
        // A shell takes the turn of the one around it, so that a part turned
        // over is turned over whole, its cavities and what they hold too.
        bool inherited = false;
        bool around_outward = false;
        if (const std::optional<std::size_t> parent = around[index]; parent.has_value()) {
            inherited = turned.at(*parent);
            around_outward = outward.at(*parent);
            cavity_of[index] = *parent;
        }
        const bool faces_out = (nesting.volume(index) >= 0.0) != inherited;
        const bool cavity = !faces_out && around_outward;
        outward[index] = !cavity;
        turned[index] = inherited != (!faces_out && !cavity);
    }
    for (std::size_t index = 0; index < shells.size(); ++index) {
        if (turned[index]) {
            for (const std::uint32_t number : shells[index]) {
                std::swap(mesh.triangles.at(number)[1], mesh.triangles.at(number)[2]);
            }
        }
    }
    return bodies_from(shells, outward, cavity_of);
}

/// The pairs of `boxes`, by index, that meet: only bodies whose boxes meet
/// can overlap. Swept along x, so that boxes apart cost no pair.
std::vector<std::array<std::size_t, 2>> meeting_pairs(std::span<const core::Aabb> boxes) {
    std::vector<std::size_t> order(boxes.size());
    std::ranges::iota(order, std::size_t{0});
    std::ranges::sort(order, {}, [&boxes](std::size_t index) { return boxes[index].min.x; });
    std::vector<std::array<std::size_t, 2>> pairs;
    for (std::size_t at = 0; at < order.size(); ++at) {
        const core::Aabb& one = boxes[order[at]];
        for (std::size_t next = at + 1;
             next < order.size() && boxes[order[next]].min.x <= one.max.x; ++next) {
            const core::Aabb& other = boxes[order[next]];
            if (other.min.y <= one.max.y && one.min.y <= other.max.y && other.min.z <= one.max.z &&
                one.min.z <= other.max.z) {
                pairs.push_back(
                    {std::min(order[at], order[next]), std::max(order[at], order[next])});
            }
        }
    }
    return pairs;
}

/// The B-rep of `mesh`'s triangles, which do not close: one planar face
/// each, sewn within the tolerance, as STL was read before Manifold.
std::expected<TopoDS_Shape, GeometryError> sew(const core::Message& source, const core::Mesh& mesh,
                                               const Interrupt& interrupt) {
    BRepBuilderAPI_Sewing sewing{kModelingTolerance.value()};
    int faces = 0;
    for (const auto& [a, b, c] : mesh.triangles) {
        BRepBuilderAPI_MakePolygon outline{to_pnt(mesh.positions.at(a)),
                                           to_pnt(mesh.positions.at(b)),
                                           to_pnt(mesh.positions.at(c)), true};
        if (!outline.IsDone()) {
            continue;
        }
        const BRepBuilderAPI_MakeFace face{outline.Wire(), true};
        if (!face.IsDone()) {
            continue;
        }
        sewing.Add(face.Face());
        ++faces;
    }
    if (faces == 0) {
        return mesh_error(source, GeometryErrorKind::InvalidArgument,
                          core::marked("Message", "no triangle has an area"));
    }
    detail::Progress progress{interrupt};
    sewing.Perform(progress.start());
    if (interrupt.stopped()) {
        return cancelled(source);
    }
    TopoDS_Shape sewn = sewing.SewedShape();
    if (sewn.IsNull()) {
        return mesh_error(source, GeometryErrorKind::KernelFailure,
                          core::marked("Message", "the triangles could not be sewn"));
    }
    return sewn;
}

/// `sewn` as solids if every face of it is in a shell that closes, one solid
/// per shell, oriented outward; else `sewn` as it is.
TopoDS_Shape solidify(const TopoDS_Shape& sewn) {
    if (TopExp_Explorer{sewn, TopAbs_FACE, TopAbs_SHELL}.More()) {
        return sewn;  // A face in no shell: open.
    }
    std::vector<TopoDS_Shell> shells;
    for (TopExp_Explorer explorer{sewn, TopAbs_SHELL}; explorer.More(); explorer.Next()) {
        const TopoDS_Shell& shell = TopoDS::Shell(explorer.Current());
        if (!BRep_Tool::IsClosed(shell)) {
            return sewn;
        }
        shells.push_back(shell);
    }
    if (shells.empty()) {
        return sewn;
    }
    const auto fix = detail::make_handle<ShapeFix_Solid>();
    if (shells.size() == 1) {
        return fix->SolidFromShell(shells.front());
    }
    TopoDS_Compound solids;
    const BRep_Builder builder;
    builder.MakeCompound(solids);
    for (const TopoDS_Shell& shell : shells) {
        builder.Add(solids, fix->SolidFromShell(shell));
    }
    return solids;
}

/// Refuses `mesh` if it cannot be imported as it is: no triangle, a corner
/// out of reach, or an index past its positions.
std::expected<void, GeometryError> check_input(const core::Message& source,
                                               const core::Mesh& mesh) {
    if (mesh.triangles.empty()) {
        return mesh_error(source, GeometryErrorKind::InvalidArgument,
                          core::marked("Message", "the mesh has no triangle"));
    }
    const auto within = [](double coordinate) {
        return std::isfinite(coordinate) && std::abs(coordinate) <= kImportReach.value();
    };
    const auto in_reach = [&within](const core::Point3& point) {
        return within(point.x) && within(point.y) && within(point.z);
    };
    if (!std::ranges::all_of(mesh.positions, in_reach)) {
        return mesh_error(
            source, GeometryErrorKind::InvalidArgument,
            core::marked("Message", "a corner is not finite, or is further than %1 mm from 0"),
            kImportReach.value());
    }
    const auto named = [&mesh](const Triangle& triangle) {
        return std::ranges::all_of(
            triangle, [&mesh](std::uint32_t corner) { return corner < mesh.positions.size(); });
    };
    if (!std::ranges::all_of(mesh.triangles, named)) {
        return mesh_error(
            source, GeometryErrorKind::InvalidArgument,
            core::marked("Message", "a triangle names a corner the mesh does not have"));
    }
    return {};
}

/// Checks each closed shell of `mesh` with Manifold, refusing the first
/// that it refuses, by its number.
std::expected<void, GeometryError> check_shells(const core::Message& source, const core::Mesh& mesh,
                                                const std::vector<Shell>& shells,
                                                const Interrupt& interrupt) {
    for (std::size_t index = 0; index < shells.size(); ++index) {
        if (interrupt.stopped()) {
            return cancelled(source);
        }
        if (auto checked = detail::to_manifold(mesh_of(mesh, shells[index])); !checked) {
            return mesh_error(source, GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "shell %1 of %2 (%3 triangles) %4"),
                              index + 1, shells.size(), shells[index].size(),
                              checked.error().message);
        }
    }
    return {};
}

/// The triangles of `body`'s shells, outside first, as a mesh of their own.
core::Mesh mesh_of(const core::Mesh& mesh, const detail::MeshBody& body) {
    Shell all;
    for (const Shell& shell : body.shells) {
        all.insert(all.end(), shell.begin(), shell.end());
    }
    return mesh_of(mesh, all);
}

/// Appends `part` to `into`, and `part_bodies`, whose shells index the
/// part's triangles, to `bodies`, their shells then indexing `into`'s.
void append(core::Mesh& into, std::vector<detail::MeshBody>& bodies, const core::Mesh& part,
            std::vector<detail::MeshBody> part_bodies) {
    const auto positions = static_cast<std::uint32_t>(into.positions.size());
    const auto triangles = static_cast<std::uint32_t>(into.triangles.size());
    into.positions.insert(into.positions.end(), part.positions.begin(), part.positions.end());
    for (const auto& [a, b, c] : part.triangles) {
        into.triangles.push_back({positions + a, positions + b, positions + c});
    }
    for (detail::MeshBody& body : part_bodies) {
        for (Shell& shell : body.shells) {
            std::ranges::transform(shell, shell.begin(), [triangles](std::uint32_t number) {
                return number + triangles;
            });
        }
        bodies.push_back(std::move(body));
    }
}

/// Unites the bodies of `mesh` that overlap, each group of them that
/// overlap one another as Manifold unites them; `bodies` and `mesh` are
/// then those of the result. Two bodies overlap where they share more than
/// a skin of the tolerance over the smaller outside: bodies that only touch
/// share no volume, or a sliver of rounding, and are left apart, whatever
/// other bodies do. The count of bodies a union took into another.
std::expected<std::size_t, GeometryError> unite_overlaps(core::Mesh& mesh,
                                                         std::vector<detail::MeshBody>& bodies,
                                                         const Interrupt& interrupt) {
    std::vector<core::Aabb> boxes;
    boxes.reserve(bodies.size());
    std::ranges::transform(
        bodies, std::back_inserter(boxes),
        [&mesh](const detail::MeshBody& body) { return box_of(mesh, body.shells.front()); });
    const std::vector<std::array<std::size_t, 2>> pairs = meeting_pairs(boxes);
    if (pairs.empty()) {
        return 0;
    }
    std::vector<core::Mesh> solids;
    solids.reserve(bodies.size());
    std::ranges::transform(bodies, std::back_inserter(solids),
                           [&mesh](const detail::MeshBody& body) { return mesh_of(mesh, body); });
    auto shared = detail::shared_volumes(solids, pairs, interrupt);
    if (!shared) {
        return std::unexpected{std::move(shared).error()};
    }
    std::vector<double> areas;
    areas.reserve(bodies.size());
    std::ranges::transform(
        bodies, std::back_inserter(areas),
        [&mesh](const detail::MeshBody& body) { return area_of(mesh, body.shells.front()); });
    std::vector<std::uint32_t> groups(bodies.size());
    std::ranges::iota(groups, std::uint32_t{0});
    bool overlap = false;
    for (std::size_t at = 0; at < pairs.size(); ++at) {
        const auto& [one, other] = pairs[at];
        const double skin = kModelingTolerance.value() * std::min(areas.at(one), areas.at(other));
        if (shared->at(at) > skin) {
            const std::uint32_t first = root_of(groups, static_cast<std::uint32_t>(one));
            const std::uint32_t second = root_of(groups, static_cast<std::uint32_t>(other));
            groups.at(std::max(first, second)) = std::min(first, second);
            overlap = true;
        }
    }
    if (!overlap) {
        return 0;
    }
    std::vector<std::vector<std::size_t>> members(bodies.size());
    for (std::size_t index = 0; index < bodies.size(); ++index) {
        members.at(root_of(groups, static_cast<std::uint32_t>(index))).push_back(index);
    }
    core::Mesh result;
    std::vector<detail::MeshBody> result_bodies;
    for (const std::vector<std::size_t>& group : members) {
        if (group.empty()) {
            continue;
        }
        if (group.size() == 1) {
            // Its shells, outside first, are runs of the part's triangles.
            std::uint32_t start = 0;
            detail::MeshBody local{.shells = {}, .closed = true};
            for (const Shell& shell : bodies[group.front()].shells) {
                Shell& run = local.shells.emplace_back(shell.size());
                std::ranges::iota(run, start);
                start += static_cast<std::uint32_t>(shell.size());
            }
            append(result, result_bodies, solids[group.front()], {std::move(local)});
            continue;
        }
        std::vector<core::Mesh> parts;
        parts.reserve(group.size());
        std::ranges::transform(group, std::back_inserter(parts), [&solids](std::size_t index) {
            return std::move(solids.at(index));
        });
        auto united = detail::unite(parts, interrupt);
        if (!united) {
            return std::unexpected{std::move(united).error()};
        }
        auto united_bodies = bodies_of(*united, shells_of(*united), interrupt);
        if (!united_bodies) {
            return detail::fail(GeometryErrorKind::Cancelled,
                                core::marked("Message", "the union of the shells was cancelled"));
        }
        append(result, result_bodies, *united, *std::move(united_bodies));
    }
    const std::size_t before = bodies.size();
    mesh = std::move(result);
    bodies = std::move(result_bodies);
    return before > bodies.size() ? before - bodies.size() : 0;
}

/// The B-rep of `kept`, which does not close: its triangles sewn, under
/// `kStlSewCap` and `kMostSewnAlongALine`.
std::expected<TopoDS_Shape, GeometryError> open_shape(const core::Message& source,
                                                      const core::Mesh& kept,
                                                      std::size_t boundary_edges,
                                                      const Interrupt& interrupt) {
    if (kept.triangles.size() > kStlSewCap) {
        return mesh_error(source, GeometryErrorKind::InvalidArgument,
                          core::marked("Message",
                                       "the mesh does not close (%1 edges are on a hole's rim), "
                                       "and has more than %2 triangles, the most that are sewn"),
                          boundary_edges, kStlSewCap);
    }
    // The kernel tries the edges that could be one against each other in every
    // order, asking nothing in between: fifteen take seconds, and twenty may
    // not end.
    if (detail::most_along_a_line(kept, kMostSewnAlongALine + 1, interrupt) > kMostSewnAlongALine) {
        return mesh_error(source, GeometryErrorKind::InvalidArgument,
                          core::marked("Message",
                                       "the mesh does not close, and more than %1 of its open "
                                       "edges run along one line, the most that are sewn"),
                          kMostSewnAlongALine);
    }
    if (interrupt.stopped()) {
        return cancelled(source);
    }
    auto sewn = sew(source, kept, interrupt);
    if (!sewn) {
        return std::unexpected{std::move(sewn).error()};
    }
    return solidify(*sewn);
}

/// The B-rep of `kept`, which closes, built directly: its shells made to wind
/// one way each, checked, sorted into bodies and, as `options` says, united
/// where they overlap; `report` is told how many triangles were turned and
/// how many bodies the union took in.
std::expected<TopoDS_Shape, GeometryError> closed_shape(
    const core::Message& source, core::Mesh& kept, const std::vector<Shell>& shells,
    const MeshImportOptions& options, const Interrupt& interrupt, MeshImportReport& report) {
    report.turned = detail::wind_one_way(kept, shells);
    if (auto checked = check_shells(source, kept, shells, interrupt); !checked) {
        return std::unexpected{std::move(checked).error()};
    }
    auto nested = bodies_of(kept, shells, interrupt);
    if (!nested) {
        return cancelled(source);
    }
    std::vector<detail::MeshBody> bodies = *std::move(nested);
    if (options.unite_overlaps) {
        auto taken = unite_overlaps(kept, bodies, interrupt);
        if (!taken) {
            return std::unexpected{std::move(taken).error()};
        }
        report.united = *taken;
    }
    if (interrupt.stopped()) {
        return cancelled(source);
    }
    core::Message failure;
    TopoDS_Shape made =
        detail::polyhedron_shape(kept, bodies, core::phrase("Message", "the mesh"), failure);
    if (made.IsNull()) {
        return mesh_error(source, GeometryErrorKind::KernelFailure, failure);
    }
    return made;
}

}  // namespace

std::expected<MeshShape, GeometryError> shape_from_mesh(const core::Mesh& mesh,
                                                        const core::Message& source,
                                                        const MeshImportOptions& options,
                                                        const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<MeshShape, GeometryError> {
        if (interrupt.stopped()) {
            return cancelled(source);
        }
        if (auto checked = check_input(source, mesh); !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        MeshImportReport report;
        report.triangles = mesh.triangles.size();
        core::Mesh kept = kept_triangles(core::weld(mesh, kModelingTolerance.value()));
        report.dropped = mesh.triangles.size() - kept.triangles.size();
        if (kept.triangles.empty()) {
            return mesh_error(source, GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "no triangle has an area"));
        }
        const core::MeshClosure closure = core::mesh_closure(kept);
        if (closure.non_manifold_edges > 0) {
            return mesh_error(
                source, GeometryErrorKind::InvalidArgument,
                core::marked("Message", "an edge is shared by more than two triangles"));
        }
        report.boundary_edges = closure.boundary_edges;
        const std::vector<Shell> shells = shells_of(kept);
        report.shells = shells.size();
        if (interrupt.stopped()) {
            return cancelled(source);
        }
        report.sewn = closure.boundary_edges > 0;
        auto made = report.sewn ? open_shape(source, kept, closure.boundary_edges, interrupt)
                                : closed_shape(source, kept, shells, options, interrupt, report);
        if (!made) {
            return std::unexpected{std::move(made).error()};
        }
        auto shape = detail::valid(
            *made, core::Message{core::marked("Message", "the import of %1"), source});
        if (!shape) {
            return std::unexpected{std::move(shape).error()};
        }
        return MeshShape{.shape = std::move(*shape), .report = report};
    });
}

}  // namespace lilivy::geometry
