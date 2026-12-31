// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <filesystem>
#include <optional>

namespace lilivy::ui {

/// The file a Qt file name (from a file dialog, say) names, for the
/// `geometry` calls that read and write files. Through UTF-16, so a name in
/// any script reaches the file system intact on every platform, whatever the
/// locale's narrow encoding; and of any length (`geometry::any_length`).
[[nodiscard]] std::filesystem::path to_path(const QString& path);

/// The name of the file at `path`, without its folder, as a person is shown
/// it: cleaned as a name read from a file is (`core::clean_name`), so that
/// one made to read as another in a line of text does not. Not for finding
/// the file.
[[nodiscard]] QString shown_name(const QString& path);

/// `path`, folders and all, as a person is shown it: each name in it cleaned
/// as `shown_name` cleans one, with the separators of the platform.
[[nodiscard]] QString shown_path(const QString& path);

/// The design to open that the command line `arguments` name, the program's
/// name first: the first argument, in full, or nothing without one. Whether
/// there is such a file, and what is in it, is for whoever opens it.
[[nodiscard]] inline std::optional<QString> design_argument(const QStringList& arguments) {
    if (arguments.size() < 2 || arguments.at(1).isEmpty()) {
        return std::nullopt;
    }
    return QFileInfo(arguments.at(1)).absoluteFilePath();
}

}  // namespace lilivy::ui
