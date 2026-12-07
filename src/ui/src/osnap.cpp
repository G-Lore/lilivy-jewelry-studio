// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/osnap.hpp"

#include <QCoreApplication>
#include <QString>

#include <utility>

#include "lilivy/core/snap.hpp"

namespace lilivy::ui {

QString snap_kind_name(core::SnapKind kind) {
    switch (kind) {
        case core::SnapKind::End:
            return QCoreApplication::translate("lilivy::ui::Osnap", "End");
        case core::SnapKind::Mid:
            return QCoreApplication::translate("lilivy::ui::Osnap", "Mid");
        case core::SnapKind::Centre:
            return QCoreApplication::translate("lilivy::ui::Osnap", "Centre");
        case core::SnapKind::Near:
            return QCoreApplication::translate("lilivy::ui::Osnap", "Near");
        case core::SnapKind::Point:
            return QCoreApplication::translate("lilivy::ui::Osnap", "Point");
        case core::SnapKind::Quad:
            return QCoreApplication::translate("lilivy::ui::Osnap", "Quad");
    }
    std::unreachable();
}

}  // namespace lilivy::ui
