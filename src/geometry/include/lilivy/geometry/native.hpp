// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>

#include "lilivy/core/name.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"

namespace lilivy::geometry {

// The native document format, `.lilivy` (ADR021). One file, little-endian:
//
// 1. a header: the magic bytes `LILIVY\x1A\0`, the format version (`uint32`)
//    and the manifest's length in bytes (`uint64`);
// 2. the manifest, UTF-8 JSON: the layers in display order (name, colour as
//    three channels, visible, locked), the current layer and the objects in
//    order (name, layer, shape; from version 2 metal: null for a plain
//    object, else its alloy's key, `18k-yellow`; from version 3 gem: null,
//    or the gem the object is, ADR022: its cut's and material's keys, its
//    size as a diameter or a length and a width, its frame's origin, z and
//    x, and its proportions by name), layers and shapes named by their index;
// 3. the shape table: a count (`uint64`), then for each shape its length
//    (`uint64`) and its B-rep in OpenCASCADE's binary form, without
//    triangulation.
//
// Ids, revisions and the undo history are not kept: a document read back
// has ids of its own and nothing to undo.

/// The format version this build writes, and the newest it reads. Every
/// older one is read too: a version 1 file's objects are plain, and no
/// object of a version 1 or 2 file is a gem. Version 4 states nothing more
/// than version 3: the facets of its gems are laid as they are today, where
/// an older file may hold solids of an earlier layout.
inline constexpr std::uint32_t kNativeVersion = 4;

/// The largest `.lilivy` file read, in bytes: 512 MiB, refused unread.
inline constexpr std::uintmax_t kNativeFileCap = std::uintmax_t{512} * 1024 * 1024;

/// The largest manifest read, in bytes: 4 MiB.
inline constexpr std::uint64_t kNativeManifestCap = std::uint64_t{4} * 1024 * 1024;

/// The most layers, and the most objects, a document file holds: what is
/// written is what can be read back.
inline constexpr std::size_t kNativeLayerCap = 1'000;
inline constexpr std::size_t kNativeObjectCap = 100'000;

/// The longest name, of a layer or an object, a document file holds, in
/// bytes of UTF-8.
inline constexpr std::size_t kNativeNameCap = core::kNameCap;

/// Writes `document`'s layers, current layer and objects to `path` as a
/// `.lilivy` file, replacing any file there. Written first beside `path`,
/// flushed to the disk, then renamed over `path`: a save that fails leaves
/// the file that was there as it was, and a crash or a loss of power leaves
/// that file or the new one, whole. A symbolic link at `path` stays, and the
/// file it leads to is replaced.
///
/// Refused as `InvalidArgument`, with nothing written, when the document
/// holds what `load_document` would refuse: more layers or objects than the
/// caps, or so much that the manifest would be longer than
/// `kNativeManifestCap`, or the file than `kNativeFileCap`. Its names are
/// never the reason: no document holds one that `load_document` would refuse
/// (`core::name_refusal`). Saving does not mark the document
/// clean: the caller does, once it holds the document that was saved.
[[nodiscard]] std::expected<void, GeometryError> save_document(const std::filesystem::path& path,
                                                               const Document& document) noexcept;

/// Reads the `.lilivy` file at `path` into a new document, its objects
/// meshed for display to within `deflection` (`Edit::add_object`), with no
/// history and marked clean.
///
/// The file is untrusted. It is refused, with a message that names it, if
/// it is larger than `kNativeFileCap`, does not start with the magic bytes,
/// is of a version newer than `kNativeVersion`, or is cut short anywhere; if
/// a length it states (the manifest's, past `kNativeManifestCap`, or a
/// shape's) runs past its end, before anything that long is allocated; if
/// its manifest is not JSON, holds a key this version does not know, lacks
/// one, or states a value of the wrong kind or out of range; if it holds
/// more layers or objects than the caps, or a name `save_document` would
/// refuse; if a shape cannot be read, names its parts so often that no walk
/// of it would end soon, is one the kernel finds invalid, or
/// reaches further than `kImportReach` from 0 (as a STEP part is checked);
/// if it states a gem of a cut or a material this version does not know, a
/// gem `core::Gem::make` refuses, or one whose solid is not its solid
/// (`is_solid_of`); or if the layer table refuses its layers (two of
/// one name). A gem keeps the solid the file holds, checked, not one made
/// again (ADR022), but for one in a file older than version 4 whose solid is
/// of an earlier layout of its facets (`is_earlier_solid_of`): that is made
/// again from the gem. The document
/// is returned only when all of the file has been read. `Cancelled` once
/// `interrupt` is stopped, which is polled between the shapes as they are read,
/// and while each is meshed.
[[nodiscard]] std::expected<Document, GeometryError> load_document(
    const std::filesystem::path& path, core::Millimetres deflection,
    const Interrupt& interrupt) noexcept;

/// `load_document(path, deflection, interrupt)`, with an interrupt that never
/// stops.
[[nodiscard]] std::expected<Document, GeometryError> load_document(
    const std::filesystem::path& path, core::Millimetres deflection) noexcept;

}  // namespace lilivy::geometry
