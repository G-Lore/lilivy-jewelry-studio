// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/print.hpp"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <Extrema_ExtAlgo.hxx>
#include <Extrema_ExtFlag.hxx>
#include <GProp_GProps.hxx>
#include <NCollection_List.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Shape.hxx>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <numbers>
#include <numeric>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "file_errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "manifold_mesh.hpp"
#include "print_checks.hpp"
#include "progress.hpp"
#include "replace_file.hpp"
#include "shape_access.hpp"
#include "topology.hpp"
#include "triangulate.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

using ShapeList = NCollection_List<TopoDS_Shape>;

/// One solid of the inputs: the kernel's, and the input it came from,
/// counted from 1.
struct Solid {
    TopoDS_Shape shape;
    std::size_t input;
    Bnd_Box box;
};

/// One solid meshed for the file: welded, closed and manifold.
using Shell = core::Mesh;

/// A binary STL file: an 80-byte header, a 4-byte triangle count, then 50
/// bytes per triangle (a normal and three corners, twelve floats, and a
/// 2-byte attribute count, 0).
constexpr std::size_t kHeaderBytes = 80;
constexpr std::size_t kTriangleBytes = 50;

/// The precision a solid's volume, and two solids' common part, are measured to
/// (relative), as `volume` measures (shape.cpp).
constexpr double kVolumePrecision = 1e-9;

using detail::PrintCheck;

/// What an export polls for a stop, and the probe it tells each place it
/// looks (print_checks.hpp).
class Watch {
public:
    Watch(const Interrupt& interrupt, const detail::PrintProbe& probe) noexcept
        : interrupt_{interrupt}, probe_{probe} {}

    /// Tells the probe that the export is at `check`.
    void at(PrintCheck check) const {
        if (const detail::PrintProbe& probe = probe_.get(); probe) {
            probe(check);
        }
    }

    /// Whether a stop has been requested, once the probe is told that the
    /// export looks at `check`.
    [[nodiscard]] bool stopped_at(PrintCheck check) const {
        at(check);
        return interrupt().stopped();
    }

    /// The interrupt itself: what the kernel polls and reports to.
    [[nodiscard]] const Interrupt& interrupt() const noexcept { return interrupt_.get(); }

private:
    std::reference_wrapper<const Interrupt> interrupt_;
    std::reference_wrapper<const detail::PrintProbe> probe_;
};

std::expected<void, GeometryError> check_options(const PrintOptions& options) {
    if (auto checked = detail::check_deflection(options.deflection); !checked) {
        return std::unexpected{std::move(checked).error()};
    }
    if (auto checked = detail::check_angular_deflection(options.angular_deflection); !checked) {
        return std::unexpected{std::move(checked).error()};
    }
    if (!std::isfinite(options.shrinkage) || options.shrinkage < 0.0 ||
        options.shrinkage > kMaxShrinkage) {
        return detail::fail(
            GeometryErrorKind::InvalidArgument,
            core::marked("Message", "the shrinkage must be from 0 to %1 %, not %2 %"),
            kMaxShrinkage * 100.0, options.shrinkage * 100.0);
    }
    return {};
}

/// The error of an export stopped through its `Interrupt`.
std::unexpected<GeometryError> cancelled() {
    return detail::fail(GeometryErrorKind::Cancelled,
                        core::marked("Message", "the export was cancelled"));
}

/// The solids of `shapes`, each a copy with no triangulation, so meshing it
/// leaves the caller's shapes as they were; refuses a shape that is not
/// solids. Looks for a stop before each solid.
std::expected<std::vector<Solid>, GeometryError> solids_of(std::span<const Shape> shapes,
                                                           const Watch& watch) {
    std::vector<Solid> solids;
    for (std::size_t index = 0; index < shapes.size(); ++index) {
        const TopoDS_Shape& occt = detail::ShapeAccess::occt(shapes[index]);
        if (!detail::is_solids(occt)) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message",
                                             "input %1 is not a solid: only closed solids "
                                             "can be printed"),
                                index + 1);
        }
        for (TopExp_Explorer found{occt, TopAbs_SOLID}; found.More(); found.Next()) {
            if (watch.stopped_at(PrintCheck::Copy)) {
                return cancelled();
            }
            BRepBuilderAPI_Copy copy{found.Current(), true, false};
            Solid solid{.shape = copy.Shape(), .input = index + 1, .box = {}};
            // A solid turned inside out (reversed) is, to the booleans, all
            // the space outside it, and meshes wound inward, which a slicer
            // reads as a void: turned outward, it is the part it bounds.
            GProp_GProps properties;
            BRepGProp::VolumeProperties(solid.shape, properties, kVolumePrecision);
            if (properties.Mass() < 0.0) {
                solid.shape.Reverse();
            }
            BRepBndLib::Add(solid.shape, solid.box, false);
            solids.push_back(std::move(solid));
        }
    }
    return solids;
}

/// The volume `first` and `second` share, measured as the booleans see
/// it, with the modeling tolerance as their fuzzy value. The kernel polls
/// the interrupt and reports to it.
std::expected<double, GeometryError> common_volume(const Solid& first, const Solid& second,
                                                   const Watch& watch) {
    BRepAlgoAPI_Common maker;
    ShapeList arguments;
    arguments.Append(first.shape);
    ShapeList tools;
    tools.Append(second.shape);
    maker.SetArguments(arguments);
    maker.SetTools(tools);
    maker.SetRunParallel(false);  // One thread of ours, not the kernel's (ADR024).
    maker.SetNonDestructive(true);
    maker.SetFuzzyValue(kModelingTolerance.value());
    detail::Progress progress{watch.interrupt()};
    watch.at(PrintCheck::Boolean);
    maker.Build(progress.start());
    if (watch.interrupt().stopped()) {
        return cancelled();
    }
    if (maker.HasErrors()) {
        if (first.input == second.input) {
            return detail::fail(
                GeometryErrorKind::KernelFailure,
                core::marked("Message", "the solids of input %1 could not be checked for overlap"),
                first.input);
        }
        return detail::fail(
            GeometryErrorKind::KernelFailure,
            core::marked("Message", "inputs %1 and %2 could not be checked for overlap"),
            first.input, second.input);
    }
    GProp_GProps properties;
    BRepGProp::VolumeProperties(maker.Shape(), properties, kVolumePrecision);
    return std::abs(properties.Mass());
}

/// Whether `first` and `second` stand further apart than the modeling
/// tolerance, by the least distance between them: the cheap test that
/// spares most pairs the boolean. The kernel finds a solid that lies
/// wholly inside the other by its vertices, and gives them no distance;
/// a pair it cannot measure is not apart, so that the boolean decides.
/// The kernel polls the interrupt and reports to it.
std::expected<bool, GeometryError> stand_apart(const Solid& first, const Solid& second,
                                               const Watch& watch) {
    detail::Progress progress{watch.interrupt()};
    watch.at(PrintCheck::Distance);
    // One thread of ours, not the kernel's (ADR024): the default.
    const BRepExtrema_DistShapeShape distance{first.shape, second.shape, Extrema_ExtFlag_MIN,
                                              Extrema_ExtAlgo_Grad, progress.start()};
    if (watch.interrupt().stopped()) {
        return cancelled();
    }
    return distance.IsDone() && !distance.InnerSolution() &&
           distance.Value() > kModelingTolerance.value();
}

/// Two of the solids, by their places in the list.
struct Pair {
    std::size_t first;
    std::size_t second;
};

/// The pairs of `solids` whose bounding boxes meet: the only ones that can
/// overlap.
std::vector<Pair> meeting(const std::vector<Solid>& solids) {
    std::vector<Pair> pairs;
    for (std::size_t first = 0; first < solids.size(); ++first) {
        for (std::size_t second = first + 1; second < solids.size(); ++second) {
            if (!solids.at(first).box.IsOut(solids.at(second).box)) {
                pairs.push_back({.first = first, .second = second});
            }
        }
    }
    return pairs;
}

/// What the overlap check found: how many pairs the boolean measured, and
/// the pairs that overlap, when they are to be united rather than refused.
struct Overlaps {
    std::size_t measured = 0;
    std::vector<Pair> pairs;
};

/// Finds the solids that overlap among `pairs`: of those that do not stand
/// apart (`stand_apart`), by their common volume. Refuses the first pair
/// that overlaps, unless `uniting` is set, when each is kept. Each pair is
/// one of `steps` stages of the interrupt, from the first.
std::expected<Overlaps, GeometryError> check_apart(const std::vector<Solid>& solids,
                                                   const std::vector<Pair>& pairs, bool uniting,
                                                   std::size_t steps, const Watch& watch) {
    const double tolerance = kModelingTolerance.value();
    const double least = tolerance * tolerance * tolerance;
    Overlaps found;
    for (std::size_t step = 0; step < pairs.size(); ++step) {
        if (watch.stopped_at(PrintCheck::Pair)) {
            return cancelled();
        }
        watch.interrupt().stage(step, steps);
        const Solid& a = solids.at(pairs.at(step).first);
        const Solid& b = solids.at(pairs.at(step).second);
        const auto apart = stand_apart(a, b, watch);
        if (!apart) {
            return std::unexpected{apart.error()};
        }
        if (*apart) {
            continue;
        }
        ++found.measured;
        const auto shared = common_volume(a, b, watch);
        if (!shared) {
            return std::unexpected{shared.error()};
        }
        if (*shared <= least) {
            continue;
        }
        if (uniting) {
            found.pairs.push_back(pairs.at(step));
            continue;
        }
        if (a.input == b.input) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message",
                             "input %1 holds solids that overlap: union them, or leave one out"),
                a.input);
        }
        return detail::fail(
            GeometryErrorKind::InvalidArgument,
            core::marked("Message", "inputs %1 and %2 overlap: union them, or leave one out"),
            a.input, b.input);
    }
    return found;
}

/// The refusal of a file of more than `kPrintTriangleCap` triangles.
std::unexpected<GeometryError> too_many_triangles() {
    return detail::fail(
        GeometryErrorKind::InvalidArgument,
        core::marked("Message",
                     "the file would hold more than %1 triangles: print at a coarser deflection"),
        kPrintTriangleCap);
}

/// Whether a mesh's `closure` is that of a closed and manifold mesh.
bool closed(const core::MeshClosure& closure) {
    return closure.boundary_edges == 0 && closure.non_manifold_edges == 0;
}

/// Meshes every solid for the file, welded, and refuses one whose mesh is
/// not closed and manifold, or more triangles than the cap. Each solid is
/// one of `steps` stages of the interrupt, from `first_stage`.
std::expected<std::vector<Shell>, GeometryError> shells_of(const std::vector<Solid>& solids,
                                                           const PrintOptions& options,
                                                           std::size_t first_stage,
                                                           std::size_t steps, const Watch& watch) {
    const double angular = options.angular_deflection.value() * std::numbers::pi / 180.0;
    std::vector<Shell> shells;
    shells.reserve(solids.size());
    std::size_t triangles = 0;
    for (std::size_t index = 0; index < solids.size(); ++index) {
        if (watch.stopped_at(PrintCheck::Mesh)) {
            return cancelled();
        }
        watch.interrupt().stage(first_stage + index, steps);
        const Solid& solid = solids.at(index);
        auto mesh = detail::triangulate(solid.shape, options.deflection, angular,
                                        Interrupt::never(), detail::MeshedFaces::Skin);
        if (!mesh) {
            return std::unexpected{std::move(mesh).error()};
        }
        Shell shell = core::weld(*mesh, kModelingTolerance.value());
        if (shell.triangles.empty()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "input %1 meshes into no triangle"),
                                solid.input);
        }
        const core::MeshClosure closure = core::mesh_closure(shell);
        if (!closed(closure)) {
            return detail::fail(
                GeometryErrorKind::KernelFailure,
                core::marked("Message",
                             "input %1 does not mesh closed: %2 open edges and %3 edges of more "
                             "than two triangles"),
                solid.input, closure.boundary_edges, closure.non_manifold_edges);
        }
        triangles += shell.triangles.size();
        if (triangles > kPrintTriangleCap) {
            return too_many_triangles();
        }
        shells.push_back(std::move(shell));
        watch.interrupt().report(1.0);
    }
    return shells;
}

/// The solids that overlap, in groups, by their places in the list: two
/// solids are in one group when a chain of overlapping pairs joins them.
/// Each group holds two or more, in order, and the groups come in the
/// order of their first solids.
std::vector<std::vector<std::size_t>> groups_of(std::size_t count,
                                                const std::vector<Pair>& overlapping) {
    // Each solid's group is named by its first solid.
    std::vector<std::size_t> group(count);
    std::ranges::iota(group, std::size_t{0});
    for (const Pair& pair : overlapping) {
        const std::size_t one = group.at(pair.first);
        const std::size_t other = group.at(pair.second);
        std::ranges::replace(group, std::max(one, other), std::min(one, other));
    }
    std::vector<std::vector<std::size_t>> groups;
    for (std::size_t first = 0; first < count; ++first) {
        std::vector<std::size_t> members;
        for (std::size_t index = first; index < count; ++index) {
            if (group.at(index) == first) {
                members.push_back(index);
            }
        }
        if (members.size() > 1) {
            groups.push_back(std::move(members));
        }
    }
    return groups;
}

/// The inputs `members`' solids came from, in words: "input 2", "inputs 1
/// and 2", "inputs 1, 2 and 4".
core::Message inputs_of(const std::vector<Solid>& solids, const std::vector<std::size_t>& members) {
    std::vector<std::size_t> inputs(members.size());
    std::ranges::transform(members, inputs.begin(),
                           [&solids](std::size_t member) { return solids.at(member).input; });
    std::ranges::sort(inputs);
    const auto [last, end] = std::ranges::unique(inputs);
    inputs.erase(last, end);
    if (inputs.size() == 1) {
        return core::Message{core::marked("Message", "input %1"), inputs.front()};
    }
    std::string before = std::format("{}", inputs.front());
    for (std::size_t index = 1; index + 1 < inputs.size(); ++index) {
        before += std::format(", {}", inputs.at(index));
    }
    return core::Message{core::marked("Message", "inputs %1 and %2"), before, inputs.back()};
}

/// What uniting the overlapping solids left: the shells for the file, in
/// order, the solids they hold, how many solids went into a union, and the
/// unions.
struct United {
    std::vector<Shell> shells;
    std::size_t solids = 0;
    std::size_t united = 0;
    std::vector<PrintUnion> unions;
};

/// How many solids `mesh`, a union, holds: its pieces of triangles joined
/// by their corners that enclose a volume wound outward. Solids found to
/// overlap by less than the print deflection can mesh apart and stay two
/// pieces; a cavity is a piece of its own, wound inward, and not a solid.
std::size_t solids_in(const core::Mesh& mesh) {
    // Each corner's piece, named by one corner of it.
    std::vector<std::uint32_t> piece(mesh.positions.size());
    std::ranges::iota(piece, std::uint32_t{0});
    const auto root = [&piece](std::uint32_t corner) {
        while (piece.at(corner) != corner) {
            piece.at(corner) = piece.at(piece.at(corner));
            corner = piece.at(corner);
        }
        return corner;
    };
    for (const auto& [a, b, c] : mesh.triangles) {
        piece.at(root(b)) = root(a);
        piece.at(root(c)) = root(a);
    }
    // Six times the signed volume each piece encloses, as `core::volume`
    // sums it: the tetrahedra its triangles make with the origin.
    std::vector<double> enclosed(mesh.positions.size(), 0.0);
    for (const auto& [a, b, c] : mesh.triangles) {
        const core::Point3& p = mesh.positions.at(a);
        const core::Point3& q = mesh.positions.at(b);
        const core::Point3& r = mesh.positions.at(c);
        enclosed.at(root(a)) += (p.x * ((q.y * r.z) - (q.z * r.y))) -
                                (p.y * ((q.x * r.z) - (q.z * r.x))) +
                                (p.z * ((q.x * r.y) - (q.y * r.x)));
    }
    return static_cast<std::size_t>(
        std::ranges::count_if(enclosed, [](double volume) { return volume > 0.0; }));
}

/// The union of the solids `members`, whose own volumes are `volumes`, into
/// `whole`.
PrintUnion union_of(const std::vector<Solid>& solids, const std::vector<std::size_t>& members,
                    const std::vector<double>& volumes, double whole) {
    std::map<std::size_t, double> parts;
    for (const std::size_t member : members) {
        parts[solids.at(member).input - 1] += volumes.at(member);
    }
    PrintUnion made{.inputs = {}, .parts = {}, .volume = whole};
    for (const auto& [input, part] : parts) {
        made.inputs.push_back(input);
        made.parts.push_back(part);
    }
    return made;
}

/// Unites each group of overlapping solids' `shells` (`detail::unite`)
/// into one mesh, put at the place of the group's first solid, and checks
/// that it is closed and manifold. The union is the last of `steps` stages
/// of the interrupt; each group is a share of it.
std::expected<United, GeometryError> unite_overlapping(
    std::vector<Shell> shells, const std::vector<Solid>& solids,
    const std::vector<std::vector<std::size_t>>& groups, const std::vector<double>& volumes,
    std::size_t steps, const Watch& watch) {
    watch.interrupt().stage(steps - 1, steps);
    std::vector<bool> taken(shells.size(), false);
    std::size_t united = 0;
    std::size_t pieces = 0;  // The solids the unions hold.
    std::vector<PrintUnion> unions;
    unions.reserve(groups.size());
    for (std::size_t at = 0; at < groups.size(); ++at) {
        // The union looks for a stop before each solid and before it unites
        // them.
        watch.at(PrintCheck::Unite);
        const std::vector<std::size_t>& members = groups.at(at);
        std::vector<core::Mesh> bodies;
        bodies.reserve(members.size());
        for (const std::size_t member : members) {
            bodies.push_back(std::move(shells.at(member)));
            taken.at(member) = true;
        }
        auto mesh = detail::unite(bodies, watch.interrupt());
        if (!mesh) {
            const GeometryError error = std::move(mesh).error();
            if (error.kind == GeometryErrorKind::Cancelled) {
                return cancelled();
            }
            if (error.kind == GeometryErrorKind::InvalidArgument) {
                return detail::fail(
                    GeometryErrorKind::KernelFailure,
                    core::marked("Message", "%1 cannot be united: the mesh of one %2"),
                    inputs_of(solids, members), error.message);
            }
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "%1 cannot be united: %2"),
                                inputs_of(solids, members), error.message);
        }
        const core::MeshClosure closure = core::mesh_closure(*mesh);
        if (mesh->triangles.empty() || !closed(closure)) {
            return detail::fail(
                GeometryErrorKind::KernelFailure,
                core::marked("Message",
                             "the union of %1 is not closed: %2 open edges and %3 edges of more "
                             "than two triangles"),
                inputs_of(solids, members), closure.boundary_edges, closure.non_manifold_edges);
        }
        pieces += solids_in(*mesh);
        unions.push_back(union_of(solids, members, volumes, core::volume(*mesh)));
        shells.at(members.front()) = *std::move(mesh);
        taken.at(members.front()) = false;
        united += members.size();
        watch.interrupt().report(static_cast<double>(at + 1) / static_cast<double>(groups.size()));
    }
    United done{.shells = {}, .solids = 0, .united = united, .unions = std::move(unions)};
    for (std::size_t index = 0; index < shells.size(); ++index) {
        if (!taken.at(index)) {
            done.shells.push_back(std::move(shells.at(index)));
        }
    }
    // A union's shell holds `pieces` solids among them; any other, one.
    done.solids = done.shells.size() - groups.size() + pieces;
    watch.interrupt().report(1.0);
    return done;
}

/// Scales every shell by `scale` about the centre of their common bounding
/// box, and gives the box as scaled.
core::Aabb scale_about_centre(std::vector<Shell>& shells, double scale) {
    core::Aabb box{.min = shells.front().positions.front(),
                   .max = shells.front().positions.front()};
    for (const Shell& shell : shells) {
        if (const auto bounds = core::bounds(shell)) {
            box.min = {.x = std::min(box.min.x, bounds->min.x),
                       .y = std::min(box.min.y, bounds->min.y),
                       .z = std::min(box.min.z, bounds->min.z)};
            box.max = {.x = std::max(box.max.x, bounds->max.x),
                       .y = std::max(box.max.y, bounds->max.y),
                       .z = std::max(box.max.z, bounds->max.z)};
        }
    }
    const core::Point3 centre{.x = (box.min.x + box.max.x) / 2.0,
                              .y = (box.min.y + box.max.y) / 2.0,
                              .z = (box.min.z + box.max.z) / 2.0};
    const auto scaled = [&centre, scale](const core::Point3& point) {
        return core::Point3{.x = centre.x + ((point.x - centre.x) * scale),
                            .y = centre.y + ((point.y - centre.y) * scale),
                            .z = centre.z + ((point.z - centre.z) * scale)};
    };
    for (Shell& shell : shells) {
        std::ranges::transform(shell.positions, shell.positions.begin(), scaled);
    }
    return {.min = scaled(box.min), .max = scaled(box.max)};
}

/// The unit normal of the triangle `a`, `b`, `c` by the right hand, or
/// zero for one with no area.
std::array<double, 3> normal_of(const core::Point3& a, const core::Point3& b,
                                const core::Point3& c) {
    const std::array<double, 3> u{b.x - a.x, b.y - a.y, b.z - a.z};
    const std::array<double, 3> v{c.x - a.x, c.y - a.y, c.z - a.z};
    const std::array<double, 3> n{(u[1] * v[2]) - (u[2] * v[1]), (u[2] * v[0]) - (u[0] * v[2]),
                                  (u[0] * v[1]) - (u[1] * v[0])};
    const double length = std::hypot(n[0], n[1], n[2]);
    if (length == 0.0) {
        return {0.0, 0.0, 0.0};
    }
    return {n[0] / length, n[1] / length, n[2] / length};
}

/// Appends `value` to `bytes`, least significant byte first, as STL wants
/// whatever the machine's order.
void put_u32(std::string& bytes, std::uint32_t value) {
    constexpr unsigned kBitsPerByte = 8;
    constexpr std::uint32_t kByteMask = 0xFFU;
    for (unsigned byte = 0; byte < 4; ++byte) {
        bytes.push_back(static_cast<char>((value >> (byte * kBitsPerByte)) & kByteMask));
    }
}

void put_float(std::string& bytes, double value) {
    put_u32(bytes, std::bit_cast<std::uint32_t>(static_cast<float>(value)));
}

/// The words that say what the file is: its units and its scale.
std::string describe(double scale) {
    return std::format("Lilivy print STL units=mm scale={:.6f}", scale);
}

bool write_binary(std::ofstream& out, const std::vector<Shell>& shells, std::size_t triangles,
                  double scale) {
    std::string header = describe(scale);
    header.resize(kHeaderBytes, ' ');
    out.write(header.data(), static_cast<std::streamsize>(header.size()));
    std::string bytes;
    put_u32(bytes, static_cast<std::uint32_t>(triangles));
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    for (const Shell& shell : shells) {
        for (const auto& [a, b, c] : shell.triangles) {
            const core::Point3& p = shell.positions.at(a);
            const core::Point3& q = shell.positions.at(b);
            const core::Point3& r = shell.positions.at(c);
            bytes.clear();
            for (const double value : normal_of(p, q, r)) {
                put_float(bytes, value);
            }
            for (const core::Point3& corner : {p, q, r}) {
                put_float(bytes, corner.x);
                put_float(bytes, corner.y);
                put_float(bytes, corner.z);
            }
            bytes.append(2, '\0');  // No attributes.
            out.write(bytes.data(), static_cast<std::streamsize>(kTriangleBytes));
        }
    }
    return static_cast<bool>(out.flush());
}

bool write_ascii(std::ofstream& out, const std::vector<Shell>& shells, double scale) {
    const std::string name = describe(scale);
    out << "solid " << name << '\n';
    for (const Shell& shell : shells) {
        for (const auto& [a, b, c] : shell.triangles) {
            const core::Point3& p = shell.positions.at(a);
            const core::Point3& q = shell.positions.at(b);
            const core::Point3& r = shell.positions.at(c);
            const auto [nx, ny, nz] = normal_of(p, q, r);
            out << std::format("  facet normal {:.9e} {:.9e} {:.9e}\n    outer loop\n", nx, ny, nz);
            for (const core::Point3& corner : {p, q, r}) {
                out << std::format("      vertex {:.9e} {:.9e} {:.9e}\n", corner.x, corner.y,
                                   corner.z);
            }
            out << "    endloop\n  endfacet\n";
        }
    }
    out << "endsolid " << name << '\n';
    return static_cast<bool>(out.flush());
}

/// What of each of the `inputs` shapes went into none of `unions`: the volumes
/// of its `solids`, less what it put in them.
std::vector<double> volumes_apart(std::size_t inputs, const std::vector<Solid>& solids,
                                  const std::vector<double>& volumes,
                                  const std::vector<PrintUnion>& unions) {
    std::vector<double> apart(inputs, 0.0);
    std::vector<bool> whole(inputs, true);
    for (std::size_t index = 0; index < solids.size(); ++index) {
        apart.at(solids.at(index).input - 1) += volumes.at(index);
    }
    for (const PrintUnion& each : unions) {
        for (std::size_t index = 0; index < each.inputs.size(); ++index) {
            apart.at(each.inputs.at(index)) -= each.parts.at(index);
            whole.at(each.inputs.at(index)) = false;
        }
    }
    // A shape all of whose solids are united has nothing apart, and not what
    // the sums leave of a rounding.
    for (std::size_t input = 0; input < inputs; ++input) {
        constexpr double kRounding = 1e-9;
        if (!whole.at(input) && std::abs(apart.at(input)) < kRounding) {
            apart.at(input) = 0.0;
        }
    }
    return apart;
}

/// Writes the file at `path`, in place of any there.
std::expected<void, GeometryError> write_file(const std::filesystem::path& path,
                                              const std::vector<Shell>& shells,
                                              std::size_t triangles, double scale, bool binary) {
    return detail::replace_file(path, detail::through_stream([&](std::ofstream& out) {
                                    return binary ? write_binary(out, shells, triangles, scale)
                                                  : write_ascii(out, shells, scale);
                                }));
}

}  // namespace

std::expected<PrintReport, GeometryError> export_print_stl(const std::filesystem::path& path,
                                                           std::span<const Shape> shapes,
                                                           const PrintOptions& options) noexcept {
    return export_print_stl(path, shapes, options, Interrupt::never());
}

std::expected<PrintReport, GeometryError> export_print_stl(const std::filesystem::path& path,
                                                           std::span<const Shape> shapes,
                                                           const PrintOptions& options,
                                                           const Interrupt& interrupt) noexcept {
    return detail::export_print_stl(path, shapes, options, interrupt, detail::PrintProbe{});
}

namespace detail {

std::expected<PrintReport, GeometryError> export_print_stl(const std::filesystem::path& path,
                                                           std::span<const Shape> shapes,
                                                           const PrintOptions& options,
                                                           const Interrupt& interrupt,
                                                           const PrintProbe& probe) noexcept {
    const Watch watch{interrupt, probe};
    return guarded([&]() -> std::expected<PrintReport, GeometryError> {
        if (auto checked = check_options(options); !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        if (shapes.empty()) {
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "nothing to print"));
        }
        auto solids = solids_of(shapes, watch);
        if (!solids) {
            return std::unexpected{std::move(solids).error()};
        }
        // Every pair checked and every solid meshed is one stage of the
        // progress, one kernel run each; uniting the solids that overlap,
        // when asked, is the last.
        const bool uniting = options.unite_overlaps;
        const std::vector<Pair> pairs = meeting(*solids);
        const std::size_t steps = pairs.size() + solids->size() + (uniting ? 1 : 0);
        const auto overlaps = check_apart(*solids, pairs, uniting, steps, watch);
        if (!overlaps) {
            return std::unexpected{overlaps.error()};
        }
        auto meshed = shells_of(*solids, options, pairs.size(), steps, watch);
        if (!meshed) {
            return std::unexpected{std::move(meshed).error()};
        }
        const std::size_t count = meshed->size();
        std::vector<double> volumes(count);
        std::ranges::transform(*meshed, volumes.begin(),
                               [](const Shell& shell) { return core::volume(shell); });
        United shells{.shells = *std::move(meshed), .solids = count, .united = 0, .unions = {}};
        if (uniting) {
            auto united = unite_overlapping(std::move(shells.shells), *solids,
                                            groups_of(solids->size(), overlaps->pairs), volumes,
                                            steps, watch);
            if (!united) {
                return std::unexpected{std::move(united).error()};
            }
            shells = *std::move(united);
        }
        // The last chance to stop: past it, the file is written.
        if (watch.stopped_at(PrintCheck::Write)) {
            return cancelled();
        }

        PrintReport report;
        report.solids = shells.solids;
        report.united = shells.united;
        report.apart = volumes_apart(shapes.size(), *solids, volumes, shells.unions);
        report.unions = std::move(shells.unions);
        report.overlap_booleans = overlaps->measured;
        report.scale = 1.0 / (1.0 - options.shrinkage);
        report.bounds = scale_about_centre(shells.shells, report.scale);
        for (const Shell& shell : shells.shells) {
            report.triangles += shell.triangles.size();
            report.volume += core::volume(shell);
        }
        // A union can cut more triangles than its solids had, where their
        // surfaces cross.
        if (report.triangles > kPrintTriangleCap) {
            return too_many_triangles();
        }
        if (auto written =
                write_file(path, shells.shells, report.triangles, report.scale, options.binary);
            !written) {
            return std::unexpected{std::move(written).error()};
        }
        return report;
    });
}

}  // namespace detail

}  // namespace lilivy::geometry
