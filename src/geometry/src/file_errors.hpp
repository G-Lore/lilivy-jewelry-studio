// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: how the operations that read or write a
// file name it, to the kernel and in their errors.

#include <algorithm>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <iterator>
#include <string>
#include <system_error>

#include "errors.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/name.hpp"
#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry::detail {

/// `path` in UTF-8, as the kernel takes a file name.
[[nodiscard]] inline std::string utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    std::string converted;
    converted.reserve(text.size());
    std::ranges::transform(text, std::back_inserter(converted),
                           [](char8_t unit) { return static_cast<char>(unit); });
    return converted;
}

/// The name of the file at `path` as a message shows it: cleaned as a name
/// read from a file is (`core::clean_name`), so that one made to read as
/// another in a line of text does not (#152).
[[nodiscard]] inline std::string shown_name(const std::filesystem::path& path) {
    return core::clean_name(utf8(path.filename()));
}

/// An error about the file at `path`: its name, then `what`.
[[nodiscard]] inline std::unexpected<GeometryError> file_error(const std::filesystem::path& path,
                                                               GeometryErrorKind kind,
                                                               const core::Message& what) {
    return fail(kind, core::marked("Message", "%1: %2"), shown_name(path), what);
}

/// As above, `what` being `text` with `values` in its places.
template <typename... Values>
[[nodiscard]] std::unexpected<GeometryError> file_error(const std::filesystem::path& path,
                                                        GeometryErrorKind kind,
                                                        core::TextFor<sizeof...(Values)> text,
                                                        const Values&... values) {
    return file_error(path, kind, core::Message{text, values...});
}

/// The size of the file at `path`, or why it cannot be read: it is not a
/// file, cannot be opened, or is empty.
[[nodiscard]] inline std::expected<std::uintmax_t, GeometryError> readable_size(
    const std::filesystem::path& path) {
    std::error_code error;
    const bool regular = std::filesystem::is_regular_file(path, error);
    if (error || !regular) {
        return file_error(path, GeometryErrorKind::InvalidArgument,
                          core::marked("Message", "there is no such file"));
    }
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error) {
        return file_error(path, GeometryErrorKind::InvalidArgument,
                          core::marked("Message", "the file cannot be read"));
    }
    if (size == 0) {
        return file_error(path, GeometryErrorKind::InvalidArgument,
                          core::marked("Message", "the file is empty"));
    }
    return size;
}

}  // namespace lilivy::geometry::detail
