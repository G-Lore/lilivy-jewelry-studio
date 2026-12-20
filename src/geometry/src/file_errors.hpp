// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: how the operations that read or write a
// file name it, to the kernel and in their errors.

#include <algorithm>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <system_error>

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

/// The size of the file at `path`, or why it cannot be read: it is not a
/// file, cannot be opened, or is empty.
[[nodiscard]] inline std::expected<std::uintmax_t, GeometryError> readable_size(
    const std::filesystem::path& path) {
    std::error_code error;
    const bool regular = std::filesystem::is_regular_file(path, error);
    if (error || !regular) {
        return file_error(path, GeometryErrorKind::InvalidArgument, "there is no such file");
    }
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error) {
        return file_error(path, GeometryErrorKind::InvalidArgument, "the file cannot be read");
    }
    if (size == 0) {
        return file_error(path, GeometryErrorKind::InvalidArgument, "the file is empty");
    }
    return size;
}

}  // namespace lilivy::geometry::detail
