// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the `.3dm` reader on bytes in memory,
// which the fuzz target runs (tests/fuzz/rhino_reader_fuzz.cpp). It reads
// as `import_3dm` reads a file, through the same conversion.

#include <cstddef>
#include <expected>
#include <span>
#include <string_view>

#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/rhino.hpp"

namespace lilivy::geometry::detail {

/// Reads `bytes` as a `.3dm` file named `name` (its file name: it names the
/// file in every error and the objects it leaves unnamed), as `import_3dm`
/// reads one.
[[nodiscard]] std::expected<RhinoImport, GeometryError> read_3dm(
    std::span<const std::byte> bytes, std::string_view name, const Interrupt& interrupt) noexcept;

}  // namespace lilivy::geometry::detail
