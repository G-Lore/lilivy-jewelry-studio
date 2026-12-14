// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: how the operations that read or write a
// file name it, to the kernel and in their errors.

#include <algorithm>
#include <expected>
#include <filesystem>
#include <format>
#include <iterator>
#include <string>
#include <string_view>

#include "errors.hpp"
#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry::detail {

/// `path` in UTF-8, as the kernel takes a file name and a message shows it.
[[nodiscard]] inline std::string utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    std::string converted;
    converted.reserve(text.size());
    std::ranges::transform(text, std::back_inserter(converted),
                           [](char8_t unit) { return static_cast<char>(unit); });
    return converted;
}

/// An error about the file at `path`: its name, then `what`.
[[nodiscard]] inline std::unexpected<GeometryError> file_error(const std::filesystem::path& path,
                                                               GeometryErrorKind kind,
                                                               std::string_view what) {
    return fail(kind, std::format("{}: {}", utf8(path.filename()), what));
}

}  // namespace lilivy::geometry::detail
