// SPDX-License-Identifier: GPL-3.0-or-later
#include "staged_file.hpp"

#include <QCoreApplication>
#include <QFileInfo>
#include <QString>
#include <QTemporaryDir>

#include <filesystem>
#include <memory>
#include <optional>
#include <system_error>
#include <utility>

#include "lilivy/ui/file_path.hpp"

namespace lilivy::ui::detail {

using namespace Qt::StringLiterals;

std::unique_ptr<QTemporaryDir> staging_beside(const QString& path) {
    auto staging =
        std::make_unique<QTemporaryDir>(QFileInfo(path).absolutePath() + u"/.lilivy-XXXXXX"_s);
    return staging->isValid() ? std::move(staging) : nullptr;
}

std::optional<QString> move_over(const QString& staged, const QString& path) {
    std::error_code error;
    std::filesystem::rename(to_path(staged), to_path(path), error);
    if (error) {
        return QCoreApplication::translate("lilivy::ui::MainWindow",
                                           "%1: the file cannot be replaced")
            .arg(QFileInfo(path).fileName());
    }
    return std::nullopt;
}

}  // namespace lilivy::ui::detail
