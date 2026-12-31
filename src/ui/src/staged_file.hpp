// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the ui layer: how a file the user named is written so that the
// one already there is kept unless the new one is whole. It is written in a
// folder of its own beside the name, then moved over it in one step.

#include <QString>
#include <QTemporaryDir>

#include <expected>
#include <memory>
#include <optional>

#include "lilivy/geometry/error.hpp"
#include "lilivy/ui/language.hpp"

namespace lilivy::ui::detail {

/// A new folder beside `path`, removed with everything in it when the last
/// owner drops it, for a job to write the file in before its landing moves
/// it over `path`; null if none can be made. Its name is short and of one
/// length, so that the file's path grows by 15 characters only, whatever
/// the file is called.
[[nodiscard]] std::unique_ptr<QTemporaryDir> staging_beside(const QString& path);

/// Moves the file at `staged` over `path`, as the exports put theirs in place
/// (`geometry::move_over`): why not, in words for
/// the user, if it could not, and then what was at `path` is as it was.
[[nodiscard]] std::optional<QString> move_over(const QString& staged, const QString& path);

/// Why a job's file did not reach `path`, if it did not: the job's own
/// refusal, or the move of the file it wrote at `staged` over `path`
/// failing. What the landing of a job that writes a file runs, on the UI
/// thread.
template <typename Written>
[[nodiscard]] std::optional<QString> place_file(
    const std::expected<Written, geometry::GeometryError>& written, const QString& staged,
    const QString& path) {
    if (!written) {
        return translated(written.error().message);
    }
    return move_over(staged, path);
}

}  // namespace lilivy::ui::detail
