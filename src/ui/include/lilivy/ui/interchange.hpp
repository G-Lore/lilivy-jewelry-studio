// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <cstddef>
#include <expected>
#include <span>

#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"

namespace lilivy::ui {

/// What reading a file gives the document: the edit that adds its objects,
/// and how many it adds.
struct Import {
    geometry::Edit edit;
    std::size_t objects;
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

}  // namespace lilivy::ui
