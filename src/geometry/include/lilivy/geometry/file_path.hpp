// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry {

/// `path`, a full path as Windows writes one, in the form Windows takes at
/// any length: with `\\?\` before it, or `\\?\UNC\` in place of the `\\` of a
/// path on another computer. Without it a path of 260 characters or more is
/// refused (#141). One in such a form already is given back as it is.
[[nodiscard]] std::u16string extended_length(std::u16string_view path);

/// `path` as the calls that read and write files are to be given it. On
/// Windows, one near the longest it takes, or past it, comes in full and in
/// its `extended_length` form, so that it can be read and written like any
/// other, and so can a file made beside it. Elsewhere, `path` itself.
[[nodiscard]] std::filesystem::path any_length(const std::filesystem::path& path);

/// Puts the file at `from`, whole and written by one of this layer's exports,
/// say, at `path`, in place of any file there, as those exports put theirs:
/// in one step, with the permissions of the old file, and at the file a
/// symbolic link at `path` leads to. Refused, naming `path`, when that cannot
/// be done or the file there is read-only: it is then as it was, and `from`
/// too.
[[nodiscard]] std::expected<void, GeometryError> move_over(
    const std::filesystem::path& from, const std::filesystem::path& path) noexcept;

}  // namespace lilivy::geometry
