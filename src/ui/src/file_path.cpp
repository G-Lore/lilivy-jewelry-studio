// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/file_path.hpp"

#include <QString>

#include <filesystem>

#include "lilivy/geometry/file_path.hpp"

namespace lilivy::ui {

std::filesystem::path to_path(const QString& path) {
    return geometry::any_length(std::filesystem::path{path.toStdU16String()});
}

}  // namespace lilivy::ui
