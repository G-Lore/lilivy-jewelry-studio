// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <filesystem>

namespace lilivy::ui {

/// The file a Qt file name (from a file dialog, say) names, for the
/// `geometry` calls that read and write files. Through UTF-16, so a name in
/// any script reaches the file system intact on every platform, whatever the
/// locale's narrow encoding.
[[nodiscard]] inline std::filesystem::path to_path(const QString& path) {
    return std::filesystem::path{path.toStdU16String()};
}

}  // namespace lilivy::ui
