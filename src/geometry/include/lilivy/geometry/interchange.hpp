// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/mesh_import.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"

namespace lilivy::geometry {

/// One object of a STEP file, as read (`import_step`) or to be written
/// (`ExportObject`): a shape, with the name, layer name and colour the file
/// carries for it.
struct ImportedObject {
    std::string name;
    std::string layer;
    core::Rgb colour;
    Shape shape;
};

/// What `export_step` writes for one object: the same fields as an imported
/// one, so that a round trip gives back what it was given.
using ExportObject = ImportedObject;

/// The most triangles `import_stl` takes: each becomes a face of the B-rep,
/// which is built and checked face by face, so the cost grows with the
/// count (ADR016 gives the measured times). One that does not close is
/// sewn, under `kStlSewCap` too.
inline constexpr std::size_t kStlTriangleCap = 50'000;

/// The largest STEP file `import_step` reads, in bytes: 256 MiB, refused
/// unread. The kernel's parser holds the whole model in memory, several
/// times the file's size, and a tessellated face has no triangle limit of
/// its own (#44); a jewel's STEP file is a few megabytes.
inline constexpr std::uintmax_t kStepFileCap = std::uintmax_t{256} * 1024 * 1024;

/// The most parts a STEP file may place, counted over every level of its
/// assemblies before the kernel makes a shape: an assembly that names one
/// part twice, in one that names it twice, and so on doubles at each level,
/// so that a file of a few kilobytes could otherwise place a billion (#43).
/// As many as a Rhino file's blocks may.
inline constexpr std::size_t kStepInstanceCap = 10'000;

/// How deep the assemblies of a STEP file may nest, its parts counted as a
/// level: the kernel goes down them by recursion.
inline constexpr std::size_t kStepNestingCap = 64;

/// The furthest from 0, on any axis, that an imported part or corner may
/// reach: ten times the modeling extent. Not the extent itself, which caps
/// what a factory takes, not what it makes: a sphere centred at the
/// extent's edge reaches past it, and a design must survive its own
/// export. A file that reaches ten metres is in the wrong unit, or damaged.
inline constexpr core::Millimetres kImportReach{10.0 * kModelingExtent.value()};

/// The colour an imported object gets when its file gives it none, nor its
/// layer one: a neutral grey.
inline constexpr core::Rgb kImportedColour{.red = 160, .green = 160, .blue = 160};

/// Reads the STEP file at `path`, with its names, layers and colours
/// (through OpenCASCADE's XCAF document, ADR016), in millimetres.
///
/// One object for each shape the file places at the top: an assembly is
/// flattened into its parts, each moved where the assembly puts it, and
/// each named for its place in the assembly if it has a name of its own,
/// else for its part. An object's layer is the first the file sets on its
/// place, else on its part, else on the first of the part's sub-shapes that
/// has one ("Default" if none); its colour is, looked for in that order,
/// a surface colour, else a general colour, else its layer's colour, else
/// `kImportedColour`. An object the file leaves unnamed is named for the
/// file, and numbered if it has several. Every name, of an object or a
/// layer, is made one a document can hold (`save_document`): what is not
/// valid UTF-8 becomes U+FFFD, control characters (bidirectional overrides
/// among them) are dropped, and it is cut, between characters, to
/// `kNativeNameCap` bytes; a name left empty counts as none.
///
/// A file that cannot be opened, is empty, is larger than `kStepFileCap`
/// (refused unread), does not start as STEP does (`ISO-10303-21`, after a
/// byte-order mark and white space), cannot be parsed or holds no shape is
/// refused, and so is one with a part the
/// kernel finds invalid or that reaches further than `kImportReach` from 0,
/// and one that refers to other files (a part kept in another file), which
/// the kernel would open from any path the file names. So is one whose
/// assemblies hold themselves, nest deeper than `kStepNestingCap` or place
/// more than `kStepInstanceCap` parts, before any shape is made, or whose
/// parts come to more together than its size accounts for (`import_refusal`),
/// before any is walked. Every
/// error's message names the file.
///
/// `Cancelled` once `interrupt` is stopped: polled by the kernel while it
/// makes the shapes, and between the parts as they are checked, but not
/// while the file is parsed.
[[nodiscard]] std::expected<std::vector<ImportedObject>, GeometryError> import_step(
    const std::filesystem::path& path, const Interrupt& interrupt) noexcept;

/// `import_step(path, interrupt)`, with an interrupt that never stops.
[[nodiscard]] std::expected<std::vector<ImportedObject>, GeometryError> import_step(
    const std::filesystem::path& path) noexcept;

/// Writes `objects` to `path` as STEP AP214, in millimetres, each a shape
/// at the top of the file with its name, layer and colour set; replaces any
/// file there. Writing nothing is refused as `InvalidArgument`.
[[nodiscard]] std::expected<void, GeometryError> export_step(
    const std::filesystem::path& path, std::span<const ExportObject> objects) noexcept;

/// Writes the faces of `shapes` to `path` as STL, binary or ASCII, meshed to
/// within `deflection` (refused below `kDeflectionFloor`, as `tessellate`
/// refuses it); replaces any file there. A shape with no face, such as a
/// curve, is left out; if no shape has a face, nothing is written and the
/// call is refused as `InvalidArgument`.
///
/// The kernel keeps the triangulation on the shapes, as `tessellate` does
/// (see `Shape`).
[[nodiscard]] std::expected<void, GeometryError> export_stl(const std::filesystem::path& path,
                                                            std::span<const Shape> shapes,
                                                            core::Millimetres deflection,
                                                            bool binary) noexcept;

/// Reads the STL file at `path`, binary or ASCII, as a polyhedral B-rep,
/// one planar face per triangle, made as `shape_from_mesh` makes a mesh's
/// (ADR016, ADR027): welded within `kModelingTolerance`, a solid for each
/// closed body (an outer shell and its cavities) with its topology built
/// directly, its triangles all turned to face one way, and bodies that overlap
/// united; a mesh that does not close is sewn. A triangle whose corners are not three points (two
/// within the tolerance, or all in a line) is left out, and so is one met before.
///
/// A file of more than `kStlTriangleCap` triangles is refused as
/// `InvalidArgument`, before its triangles are read where the file says how
/// many it has (a binary file), and an ASCII file too large to hold that
/// many is refused unread. A file is binary when its size is what the
/// triangle count in its header makes it, else ASCII, which must start with
/// `solid` (keywords in any case; a number may start with `+`). A file that
/// cannot be opened, is empty or holds no triangle is refused too, and so is
/// one with a vertex that is not three numbers, a facet that is not three
/// vertices, a corner that is not finite or is further than `kImportReach`
/// from 0, and whatever `shape_from_mesh` refuses; every error's message
/// names the file. `Cancelled` once `interrupt` is stopped, which is polled
/// between the steps.
[[nodiscard]] std::expected<MeshShape, GeometryError> import_stl(
    const std::filesystem::path& path, const Interrupt& interrupt) noexcept;

/// `import_stl(path, interrupt)`'s shape, read with an interrupt that never
/// stops.
[[nodiscard]] std::expected<Shape, GeometryError> import_stl(
    const std::filesystem::path& path) noexcept;

}  // namespace lilivy::geometry
