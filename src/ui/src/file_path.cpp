// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/file_path.hpp"

#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <filesystem>

#include "lilivy/core/name.hpp"
#include "lilivy/geometry/file_path.hpp"

namespace lilivy::ui {

std::filesystem::path to_path(const QString& path) {
    return geometry::any_length(std::filesystem::path{path.toStdU16String()});
}

namespace {

QString cleaned(const QString& name) {
    return QString::fromStdString(core::clean_name(name.toStdString()));
}

}  // namespace

QString shown_name(const QString& path) { return cleaned(QFileInfo(path).fileName()); }

QString shown_path(const QString& path) {
    QStringList names = path.split(u'/');
    std::ranges::transform(names, names.begin(), cleaned);
    return QDir::toNativeSeparators(names.join(u'/'));
}

}  // namespace lilivy::ui
