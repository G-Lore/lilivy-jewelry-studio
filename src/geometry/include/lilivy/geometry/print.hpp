// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// The deflection a print file is meshed to by default: five micrometres,
/// finer than any printer or casting resin resolves (plan owner answer Q5).
inline constexpr core::Millimetres kPrintDeflection{0.005};

/// The angle by default between the normals at two neighbouring nodes of a
/// curved face's print mesh: what bounds the triangles on a small radius,
/// which the deflection alone lets be coarse.
inline constexpr core::Degrees kPrintAngularDeflection{20.0};

/// The largest shrinkage allowance a print file takes: a fifth. Casting
/// metals shrink by about 1 to 2.5 %, resins by a few per cent; a fifth
/// is a typing error.
inline constexpr double kMaxShrinkage = 0.2;

/// The most triangles a print file holds, all its solids together: about
/// a hundred megabytes as binary STL. A jewel meshed at `kPrintDeflection`
/// takes some hundreds of thousands.
inline constexpr std::size_t kPrintTriangleCap = 2'000'000;

/// How `export_print_stl` meshes and writes.
struct PrintOptions {
    /// The furthest a triangle may lie from the true surface; at least
    /// `kDeflectionFloor`.
    core::Millimetres deflection = kPrintDeflection;
    /// The largest angle between the normals at two neighbouring nodes of
    /// a curved face; at least `kAngularDeflectionFloor` and at most 90
    /// degrees.
    core::Degrees angular_deflection = kPrintAngularDeflection;
    /// The fraction a casting or a resin shrinks by, from 0 to
    /// `kMaxShrinkage`: the file is made larger by `1 / (1 − shrinkage)`,
    /// so that it shrinks to the size designed.
    double shrinkage = 0.0;
    /// Binary STL, else ASCII.
    bool binary = true;
    /// Unite solids that overlap into one closed mesh each, rather than
    /// refuse them. Off unless asked for: a union changes the part, and
    /// overlapping solids are as often a design's mistake as its intent.
    bool unite_overlaps = false;
};

/// What `export_print_stl` wrote.
/// Solids that overlap, united into one (`PrintOptions::unite_overlaps`): the
/// shapes they came from, by their place among those printed, from 0, in
/// order and each once; the volume of what each of those put in, in cubic
/// millimetres; and the volume of the whole, the overlaps counted once. As
/// designed, without the shrinkage allowance.
struct PrintUnion {
    std::vector<std::size_t> inputs;
    std::vector<double> parts;
    double volume = 0.0;
};

struct PrintReport {
    /// The solids in the file, every shape's together: a union of solids
    /// that overlap counts as one, unless solids that overlap by less than
    /// the deflection mesh apart, which stay two.
    std::size_t solids = 0;
    /// The solids that went into a union (`PrintOptions::unite_overlaps`):
    /// 0 when none overlap, or when they are refused.
    std::size_t united = 0;
    /// The unions they went into.
    std::vector<PrintUnion> unions;
    /// For each shape printed, the volume of its solids that went into none, in
    /// cubic millimetres, as designed.
    std::vector<double> apart;
    /// Its triangles.
    std::size_t triangles = 0;
    /// The volume its triangles enclose, in cubic millimetres, as written:
    /// the shrinkage allowance included.
    double volume = 0.0;
    /// The box holding every vertex, as written.
    core::Aabb bounds{};
    /// The uniform scale applied about the centre of the solids' bounding
    /// box: `1 / (1 − shrinkage)`.
    double scale = 1.0;
    /// The pairs of solids whose overlap a boolean measured: those whose
    /// bounding boxes meet and that come within `kModelingTolerance` of
    /// each other. The rest were told apart by their distance alone.
    std::size_t overlap_booleans = 0;
};

/// Writes `shapes` to `path` as an STL file for a printer or a casting
/// house, or refuses with the reason and writes nothing; replaces any file
/// there, through a file beside it renamed over it.
///
/// Each shape must be solids (`is_solids`): a curve or an open surface
/// cannot be printed. Every solid is taken as a copy, turned outward if it
/// is inside out (reversed), so the shapes are left as they were. Each is
/// meshed at `options`' deflections, welded (`core::weld`, within
/// `kModelingTolerance`), and must be closed and manifold
/// (`core::mesh_closure`), which the triangulation of a valid solid is.
/// Solids that overlap are refused, "union them, or leave one out": a slicer
/// reads two overlapping shells as one part or as none. Two solids overlap
/// when their bounding boxes meet and they share a volume larger than the
/// cube of `kModelingTolerance`; solids that only touch do not. The volume
/// is measured by a boolean, the costly part of the check, only for solids
/// that come within the tolerance of each other or lie one inside the
/// other: their least distance is found first (`overlap_booleans`).
///
/// With `unite_overlaps`, solids that overlap are united instead: once
/// each is meshed, welded and found closed, the solids joined by a chain
/// of overlapping pairs become one mesh, their union on the mesh (Manifold,
/// ADR027), which must be closed and manifold too, written at the place of
/// the group's first solid (`united`). Solids that only touch stay apart.
/// More than `kPrintTriangleCap` triangles are refused, before a union and
/// after it.
///
/// Everything is then scaled by `1 / (1 − shrinkage)` about the centre of
/// the solids' bounding box, and written in millimetres, one shell per
/// solid; a binary file's header says `units=mm` and the scale, and so
/// does an ASCII file's `solid` line. Inputs are named in errors by their
/// place among `shapes`, counted from 1 ("input 2").
[[nodiscard]] std::expected<PrintReport, GeometryError> export_print_stl(
    const std::filesystem::path& path, std::span<const Shape> shapes,
    const PrintOptions& options) noexcept;

/// `export_print_stl`, polling `interrupt` for a stop between two solids
/// checked for overlap, two solids meshed and two unions, from inside each
/// overlap check (its distance and its boolean) and between a union's
/// steps, and reporting its progress to it: every pair checked and every
/// solid meshed is one stage, and so is uniting them all. Stopped, it is
/// `Cancelled`, and writes nothing: no stop is seen once the file is being
/// written.
[[nodiscard]] std::expected<PrintReport, GeometryError> export_print_stl(
    const std::filesystem::path& path, std::span<const Shape> shapes, const PrintOptions& options,
    const Interrupt& interrupt) noexcept;

}  // namespace lilivy::geometry
