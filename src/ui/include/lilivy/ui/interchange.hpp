// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

#include <cstddef>
#include <expected>
#include <span>
#include <vector>

#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/print.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::ui {

/// What reading a file gives the document: the edit that adds its objects,
/// and how many it adds.
struct Import {
    geometry::Edit edit;
    std::size_t objects = 0;
};

/// Reads the STEP or STL file at `path`, by its name's extension (`.step`,
/// `.stp` or `.stl`, in any case), and makes the edit that adds what it
/// holds to `document`: one undo step, meshed for display to within
/// `kDisplayDeflection`, applied only when pushed.
///
/// A STEP file's objects keep their names and go on the layers the file
/// names, matched to the document's by exact name; a layer the document
/// lacks is added, in the colour of the first object on it, since objects
/// are drawn in their layer's colour (ADR016). An STL file is one object,
/// named for the file, on the current layer. Returns why not, in words for
/// the user, if the file cannot be read or meshed.
[[nodiscard]] std::expected<Import, QString> import_file(const geometry::Document& document,
                                                         const QString& path);

/// Writes the objects `ids` name to `path`, as STEP or STL by its name's
/// extension. STEP keeps each object's name,
/// layer and its layer's colour; STL is binary, meshed to within
/// `kDisplayDeflection`, and leaves out objects with no face, such as
/// curves. Returns why not, in words for the user, if `ids` is empty, if one
/// names no object, or if the file cannot be written.
[[nodiscard]] std::expected<void, QString> export_file(const geometry::Document& document,
                                                       std::span<const geometry::ObjectId> ids,
                                                       const QString& path);

/// What File > Export for Printing wrote: the file's report, what its metal
/// objects weigh cast, and how many gems it left out.
struct PrintExport {
    geometry::PrintReport report;
    /// The objects cast in a metal among those printed.
    std::size_t metal_objects = 0;
    /// What they weigh cast, summed (`core::casting_weight` of each one's
    /// volume as designed, the shrinkage allowance aside).
    double metal_grams = 0.0;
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
/// order's tally with the file's report and the shrinkage; or the
/// geometry's error, nothing written, its message in words for the user:
/// that layer counts its inputs ("inputs 1 and 2 overlap"), so with more
/// than one object printed, the message ends with the objects by number.
/// A stop is `Cancelled`.
[[nodiscard]] std::expected<PrintExport, geometry::GeometryError> print_shapes(
    std::span<const geometry::Shape> shapes, const PrintOrder& order, const QString& path,
    const geometry::PrintOptions& options, const geometry::Interrupt& interrupt);

/// What `print` wrote, in lines for a person: solids and triangles, volume,
/// size, the metal's weight cast (or that no object is metal), the scale
/// for a shrinkage allowance, and the gems and the other objects left out.
[[nodiscard]] QString print_summary(const PrintExport& print);

}  // namespace lilivy::ui
