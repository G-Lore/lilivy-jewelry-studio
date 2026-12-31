// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: how every file it writes takes the place of
// the one already there, which may be the user's only copy of a design.

#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <ios>
#include <utility>

#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry::detail {

/// Sends what the system still holds in memory of the file at `path` to the
/// disk, and returns whether it got there. True too on a file system that
/// cannot be asked to.
[[nodiscard]] bool flush_to_disk(const std::filesystem::path& path) noexcept;

/// Writes a file whole at the name it is given, where there is an empty one,
/// and returns whether it could.
using WriteFile = std::function<bool(const std::filesystem::path&)>;

/// Puts the file `write` writes at `path`, in place of any file there. It is
/// written beside `path` under a name no file has, flushed to the disk
/// (`flush`, which only a test gives), then renamed over `path` in one step.
/// So an error on the way leaves the file that was there as it was, and so
/// does a crash or a loss of power, after which `path` is the old file or the
/// new one, whole. Where `path` is a symbolic link, the file it leads to is
/// the one replaced, and the link stays.
/// The new file has the permissions of the old one; of those Windows keeps,
/// only whether it is read-only.
///
/// Refused, naming `path`, when the file cannot be written or put in place, or
/// the one there is read-only, with nothing left beside it. A crash may leave the file being
/// written: its name starts with `.lilivy-`.
[[nodiscard]] std::expected<void, GeometryError> replace_file(
    const std::filesystem::path& path, const WriteFile& write,
    const std::function<bool(const std::filesystem::path&)>& flush = flush_to_disk);

/// A `WriteFile` of what `put` writes to a stream, a `bool(std::ofstream&)`
/// that returns whether it could.
template <typename Put>
[[nodiscard]] WriteFile through_stream(Put put) {
    return [put = std::move(put)](const std::filesystem::path& name) {
        std::ofstream out{name, std::ios::binary | std::ios::trunc};
        const bool written = out.is_open() && put(out);
        // Closed here, and checked: the last bytes can fail to reach the
        // file at the close, after the writes said nothing.
        out.close();
        return written && !out.fail();
    };
}

}  // namespace lilivy::geometry::detail
