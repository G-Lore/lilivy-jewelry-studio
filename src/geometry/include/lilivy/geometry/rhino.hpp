// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <vector>

#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"

namespace lilivy::geometry {

// Rhino `.3dm` files, read and written through openNURBS (ADR026). No openNURBS type
// appears here: the library is linked to the geometry layer alone.

/// The largest `.3dm` file read, in bytes: 512 MiB, as for a `.lilivy`
/// file, refused unread.
inline constexpr std::uintmax_t kRhinoFileCap = std::uintmax_t{512} * 1024 * 1024;

/// The most objects a file's block instances may place, counted over every
/// level of nesting before anything is converted: a block of two blocks of
/// two blocks... doubles at each level, so a file of a few kilobytes could
/// otherwise place millions (#43's lesson). Each placed object is a
/// conversion and a check of its own.
inline constexpr std::size_t kRhinoInstanceCap = 10'000;

/// The most bytes of geometry, as openNURBS holds it, that block instances
/// may place, each object counted once for every place an instance puts
/// it, summed before anything is converted: as much as a file at
/// `kRhinoFileCap` holds, so that instancing never costs more than a file
/// the reader would take anyway. Without it, ten thousand placements of
/// one large mesh would come from a file of a megabyte.
inline constexpr std::uintmax_t kRhinoPlacedCap = kRhinoFileCap;

/// How deep blocks may nest: an instance of a block holding an instance of
/// a block counts 2.
inline constexpr std::size_t kRhinoNestingCap = 32;

/// What `import_3dm` read, for the user to be told.
struct RhinoImportReport {
    /// The objects imported, by what they were in the file: each counted
    /// once for every place an instance puts it.
    std::size_t breps = 0;
    std::size_t extrusions = 0;
    std::size_t surfaces = 0;
    std::size_t subds = 0;
    std::size_t meshes = 0;
    std::size_t curves = 0;
    /// Of those, the ones an instance of a block placed.
    std::size_t instances = 0;
    /// What was not imported, one line each: an object that could not be
    /// converted, named, with why; a kind that is never imported (points,
    /// annotations, hatches...), with how many; a linked block, with its
    /// instances; and the instances of a block the file does not hold, or
    /// placed by a map that is not an invertible affine one, with how many.
    std::vector<core::Message> left_out;
    /// The millimetres in one of the file's units, which every coordinate
    /// was multiplied by.
    double unit_scale = 1.0;
};

/// A `.3dm` file's objects, and what was done to read them.
struct RhinoImport {
    std::vector<ImportedObject> objects;
    RhinoImportReport report;
};

/// Reads the Rhino `.3dm` file at `path` (Rhino 2 to 8), in millimetres.
///
/// One object for each B-rep, extrusion, surface, SubD (through its B-rep
/// form), mesh (made a B-rep as `shape_from_mesh` makes one) and curve (a
/// wire); a block instance is flattened, one object for each object its
/// block holds, at every level, placed where the instances put it. A B-rep
/// is a solid where the file's is one and its faces close once sewn within
/// the file's absolute tolerance (at least `kModelingTolerance`, at most
/// 0.1 mm). An object is named as the file names it, else for its block,
/// else for the file, numbered if there are several; its layer is its
/// layer's full path, its parents' names joined by `::`; its colour is its
/// own if the file says so, else its instance's, else its layer's. Every
/// name is cleaned as `import_step` cleans one.
///
/// The file is untrusted. It is refused, with a message that names it, if
/// it cannot be opened, is empty, is larger than `kRhinoFileCap`, is not a
/// `.3dm` archive or is damaged; if its unit cannot be read; if a block
/// holds an instance of itself, at any depth, or blocks nest deeper than
/// `kRhinoNestingCap` or place more than `kRhinoInstanceCap` objects or
/// more than `kRhinoPlacedCap` bytes of geometry (all counted before
/// anything is converted); if it would give more objects than
/// `kNativeObjectCap`, or on more layers than
/// `kNativeLayerCap`, which a document can save; or if no object in it can
/// be imported. Only its settings, layers, blocks and objects are read,
/// never a bitmap, texture, embedded file or history, and never another
/// file a linked block names: such a block is left out, and so is an
/// instance whose map, with those above it, is not an invertible affine
/// one.
///
/// An object that cannot be converted, or whose shape the kernel finds
/// invalid or reaches further than `kImportReach` from 0, is left out and
/// named in the report, and the rest imported. `Cancelled` once
/// `interrupt` is stopped, which is polled between objects. openNURBS's
/// reader is not hardened: a fault inside it ends the process (ADR026).
[[nodiscard]] std::expected<RhinoImport, GeometryError> import_3dm(
    const std::filesystem::path& path, const Interrupt& interrupt) noexcept;

/// The `.3dm` archive version that Rhino 7 opens, and every Rhino after it.
inline constexpr int kRhino7Archive = 70;

/// The `.3dm` archive version that only Rhino 8 opens, and after it.
inline constexpr int kRhino8Archive = 80;

/// How `export_3dm` writes a file.
struct RhinoExportOptions {
    /// The archive version: `kRhino7Archive` or `kRhino8Archive`.
    int archive_version = kRhino7Archive;
};

/// What `export_3dm` did that whoever opens the file in Rhino may not expect.
struct RhinoExportReport {
    /// The layers Rhino holds under another name, each with both names: it
    /// takes two layers under the same one whose names differ only in
    /// capitals for one name, so the second is given a number ("gold" beside
    /// "Gold" is "gold 02").
    std::vector<core::Message> renamed;
};

/// Writes `objects` to `path` as a Rhino `.3dm` archive of
/// `options.archive_version`, in millimetres, with an absolute tolerance
/// of `kModelingTolerance`, through openNURBS (ADR026). The file is
/// written beside `path` and renamed over it, so that a failure on the way
/// leaves the file that was there whole.
///
/// An object whose shape has faces is one B-rep, which `import_3dm` reads
/// back as it was: its faces made NURBS surfaces (a plane, a cylinder or a
/// sphere exactly, as a rational one), its edges NURBS curves, each face's
/// boundaries trims of its parameter curves, a seam two trims of one edge
/// and a pole a singular trim; a solid is a closed B-rep. An object with
/// no face is one curve for each of its wires, and for each edge outside a
/// wire: a NURBS curve for one edge, a poly curve for several.
///
/// Each object keeps its name, and goes on the layer whose full path is
/// its `layer`: split at `::` into one layer for each level, an empty
/// level left out ("Default" if none is left). A layer takes the colour of
/// the first object on it or below it, and an object of its layer's colour
/// takes it from the layer, any other its own. Every name is cleaned as
/// `import_3dm` cleans one read, then made one Rhino takes: trimmed of
/// white space at its ends, with `^` before a first character that is a
/// bracket, as Rhino itself writes one; an empty object name is none.
///
/// Refused, nothing written: no object, an archive version that is
/// another, an object with faces and edges outside any face too, or with
/// neither, a shape openNURBS finds invalid once converted (named, with
/// openNURBS's account of why), and a file that cannot be written; every
/// error's message names the file. `Cancelled` once `interrupt` is
/// stopped, which is polled between objects, with nothing written.
[[nodiscard]] std::expected<RhinoExportReport, GeometryError> export_3dm(
    const std::filesystem::path& path, std::span<const ExportObject> objects,
    const RhinoExportOptions& options, const Interrupt& interrupt) noexcept;

}  // namespace lilivy::geometry
