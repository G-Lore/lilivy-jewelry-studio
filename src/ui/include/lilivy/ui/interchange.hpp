// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/print.hpp"
#include "lilivy/geometry/rhino.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::ui {

/// What reading a file gives the document: the edit that adds its objects,
/// how many it adds, and what the user should be told besides, one phrase
/// each: what was left out of a Rhino file ("left out: 12 annotations,
/// which are never imported"), and what was done to an STL file's mesh
/// ("3 triangles with no area, or met twice, left out").
struct Import {
    geometry::Edit edit;
    std::size_t objects = 0;
    QStringList notes;
};

/// Why a design of `objects` objects on `layers` layers could not be saved,
/// in words for the user, if it could not: it would hold more than a
/// `.lilivy` file does (`geometry::kNativeObjectCap`, `kNativeLayerCap`).
/// An import that would leave the document so is refused, rather than
/// leave every later Save refused.
[[nodiscard]] std::optional<QString> unsaveable(std::size_t objects, std::size_t layers);

/// Why File > Import refuses `path` before anything is read, in words for
/// the user, if it does: its name's extension is not one `import_file`
/// reads, or it is an STL file and the current layer of `layers`, which it
/// would go on, is locked. `import_file` refuses the same; this is the part
/// of it cheap enough for the UI thread.
[[nodiscard]] std::optional<QString> unimportable(const core::LayerTable& layers,
                                                  const QString& path);

/// Reads the STEP, STL or Rhino file at `path`, by its name's extension
/// (`.step`, `.stp`, `.stl` or `.3dm`, in any case), and makes the edit that
/// adds what it holds to a document whose layers are `layers`: one undo
/// step, meshed for display to within `kDisplayDeflection`, applied only
/// when pushed. What File > Import runs as a job (ADR024): `layers` is a
/// copy made on the UI thread, every shape is made here, and `interrupt`
/// is polled by the readers that take one (STL and Rhino) and between the
/// steps.
///
/// A STEP or Rhino file's objects keep their names and go on the layers the
/// file names (a Rhino layer by its full path, "Metal::Shank"), matched to
/// the document's by exact name; a layer the document lacks is added, in
/// the colour of the first object on it, since objects are drawn in their
/// layer's colour (ADR016). An STL file is one object, named for the file,
/// on the current layer. Returns why not, in words for the user, if the
/// file cannot be read or meshed, if a layer it would add objects to is
/// locked, if the layers it would add would leave the document more than
/// `unsaveable` allows, or if `interrupt` stopped ("Cancelled").
[[nodiscard]] std::expected<Import, QString> import_file(const core::LayerTable& layers,
                                                         const QString& path,
                                                         const geometry::Interrupt& interrupt);

/// Writes the objects `ids` name to `path`, as STEP or STL by its name's
/// extension. STEP keeps each object's name,
/// layer and its layer's colour; STL is binary, meshed to within
/// `kDisplayDeflection`, and leaves out objects with no face, such as
/// curves. Returns why not, in words for the user, if the name's extension
/// is another (a `.3dm` file is written as a job: `exports_as_job`), if
/// `ids` is empty, if one names no object, or if the file cannot be
/// written.
[[nodiscard]] std::expected<void, QString> export_file(const geometry::Document& document,
                                                       std::span<const geometry::ObjectId> ids,
                                                       const QString& path);

/// Whether File > Export writes `path` as a job, on the document's worker
/// rather than at once: a `.3dm` name, in any case, since openNURBS runs
/// in a job only (ADR026).
[[nodiscard]] bool exports_as_job(const QString& path);

/// What an export of the objects `ids` writes for each, in their order:
/// its name, its layer's name and its layer's colour, which every object
/// is drawn in (ADR016), and its shape, the document's own. Returns why
/// not, in words for the user, if `ids` is empty or one names no object.
[[nodiscard]] std::expected<std::vector<geometry::ExportObject>, QString> export_objects(
    const geometry::Document& document, std::span<const geometry::ObjectId> ids);

/// Writes `objects` to the `.3dm` file at `path`, as a Rhino 7 archive
/// (`geometry::export_3dm`, polling `interrupt`): what Export's job runs on
/// the worker for a `.3dm` name. The geometry's error, nothing written, its
/// message in words for the user; a stop is `Cancelled`.
[[nodiscard]] std::expected<geometry::RhinoExportReport, geometry::GeometryError> export_rhino(
    std::span<const geometry::ExportObject> objects, const QString& path,
    const geometry::Interrupt& interrupt);

/// What File > Export for Printing wrote: the file's report, what its metal
/// objects weigh cast, and how many gems it left out.
struct PrintExport {
    geometry::PrintReport report;
    /// The objects cast in a metal among those printed.
    std::size_t metal_objects = 0;
    /// What they weigh cast (`core::casting_weight` of each one's volume as
    /// designed, the shrinkage allowance aside), summed. Where parts are
    /// united (`geometry::PrintUnion`), the whole of each union is weighed
    /// instead, as the alloy of the metal in it: a plain part in it, a head
    /// say, is cast with the rest, and an overlap is weighed once.
    double metal_grams = 0.0;
    /// That a union holds metal of different alloys: its parts are then
    /// weighed one by one, each as its own, so that what they share counts
    /// twice and a plain part in it is not weighed.
    bool metal_approximate = false;
    /// The gems among the objects asked for: stones are set in a cast
    /// piece, not printed with it, so they are left out of the file.
    std::size_t gems_left_out = 0;
    /// The objects that are not solids (curves, surfaces) left out of a
    /// print of the whole document.
    std::size_t others_left_out = 0;
    /// The shrinkage allowance the file was scaled for, a fraction.
    double shrinkage = 0.0;
};

/// Which objects Export for Printing was given: the ones the user chose,
/// each of which must be printable, or every object of the document, of
/// which only the solids are printed.
enum class PrintScope : std::uint8_t { Chosen, Everything };

/// What Export for Printing writes, read from the document on the UI
/// thread before the job starts: the objects whose solids go into the
/// file, in order; their names, numbered as the geometry layer numbers its
/// inputs ("1: Shank"); and what is counted before anything is written:
/// the gems and the other objects left out, and the metal and its weight.
struct PrintOrder {
    std::vector<geometry::ObjectId> ids;
    QStringList names;
    /// What each object printed is cast in, none for a plain part, and what it
    /// weighs by itself, in grams.
    struct Cast {
        std::optional<core::Alloy> alloy;
        double grams = 0.0;
    };
    std::vector<Cast> casts;
    /// Its `report` and `shrinkage` are set once the file is written.
    PrintExport tally;
};

/// What Export for Printing of the objects `ids` to the STL file at `path`
/// will write, gems left out; or why nothing can be, in words for the
/// user. An object that is not a solid, such as a ring's rail or profile
/// curve, is refused by name when `scope` is `Chosen`, and left out and
/// counted when it is `Everything`. Also refused: `ids` empty, an id that
/// names no object, leaving nothing to print, and a name with another
/// extension than `.stl` (in any case).
[[nodiscard]] std::expected<PrintOrder, QString> print_order(
    const geometry::Document& document, std::span<const geometry::ObjectId> ids, PrintScope scope,
    const QString& path);

/// Writes `shapes`, the shapes of `order`'s objects in its order, to the
/// STL file at `path` for a printer or a casting house
/// (`geometry::export_print_stl`, with `options`, polling `interrupt`):
/// what Export for Printing's job runs on the worker. The export is the
/// order's tally with the file's report and the shrinkage, its metal
/// weighed again when parts were united (`PrintExport::metal_grams`); or the
/// geometry's error, nothing written, its message in words for the user:
/// that layer counts its inputs ("inputs 1 and 2 overlap"), so with more
/// than one object printed, the message ends with the objects by number.
/// A stop is `Cancelled`.
[[nodiscard]] std::expected<PrintExport, geometry::GeometryError> print_shapes(
    std::span<const geometry::Shape> shapes, const PrintOrder& order, const QString& path,
    const geometry::PrintOptions& options, const geometry::Interrupt& interrupt);

/// What `print` wrote, in lines for a person: solids and triangles, the
/// overlapping parts united (if any), volume,
/// size, the metal's weight cast (or that no object is metal, or that it
/// is about that when united parts were weighed one by one), the scale
/// for a shrinkage allowance, and the gems and the other objects left out.
[[nodiscard]] QString print_summary(const PrintExport& print);

/// How many of the notes of an import or an export the status bar quotes; the Command log
/// lists them all.
inline constexpr qsizetype kQuotedNotes = 3;

/// `done`, a line for the status bar, then the first `kQuotedNotes` of
/// `notes` and how many more there are ("Exported to ring.3dm (a; b; c; and
/// 2 more in the Command log)").
[[nodiscard]] QString with_notes(const QString& done, const QStringList& notes);

/// What an import of the file named `file` added, in a line for the status
/// bar: how many objects, then its `notes` (`with_notes`).
[[nodiscard]] QString import_summary(std::size_t objects, const QStringList& notes,
                                     const QString& file);

}  // namespace lilivy::ui
