// SPDX-License-Identifier: GPL-3.0-or-later
#include "staged_file.hpp"

#include <QFileInfo>
#include <QString>
#include <QTemporaryDir>

#include <memory>
#include <optional>
#include <utility>

#include "lilivy/geometry/file_path.hpp"
#include "lilivy/ui/file_path.hpp"
#include "lilivy/ui/language.hpp"

namespace lilivy::ui::detail {

using namespace Qt::StringLiterals;

std::unique_ptr<QTemporaryDir> staging_beside(const QString& path) {
    auto staging =
        std::make_unique<QTemporaryDir>(QFileInfo(path).absolutePath() + u"/.lilivy-XXXXXX"_s);
    return staging->isValid() ? std::move(staging) : nullptr;
}

std::optional<QString> move_over(const QString& staged, const QString& path) {
    if (const auto moved = geometry::move_over(to_path(staged), to_path(path)); !moved) {
        return translated(moved.error().message);
    }
    return std::nullopt;
}

}  // namespace lilivy::ui::detail
