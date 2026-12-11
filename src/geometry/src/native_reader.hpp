// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the `.lilivy` reader on a stream, which
// `load_document` runs on a file and the fuzz target on bytes in memory
// (tests/fuzz/native_reader_fuzz.cpp).

#include <cstdint>
#include <expected>
#include <istream>
#include <string>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry::detail {

/// Reads a `.lilivy` document of `size` bytes from `in`, as `load_document`
/// reads a file; `name` names it in every error's message. `size` bounds
/// every length the bytes state: give the true size, or less.
[[nodiscard]] std::expected<Document, GeometryError> read_document(
    std::istream& in, std::uintmax_t size, const std::string& name,
    core::Millimetres deflection) noexcept;

}  // namespace lilivy::geometry::detail
