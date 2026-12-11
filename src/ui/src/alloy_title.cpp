// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/alloy_title.hpp"

#include <QCoreApplication>
#include <QString>
#include <QtGlobal>

#include "lilivy/core/alloy.hpp"

namespace lilivy::ui {

QString alloy_title(core::Alloy alloy) {
    // Each literal is marked where it stands, so that lupdate finds it.
    const auto title = [](const char* text) {
        return QCoreApplication::translate("lilivy::ui::Alloys", text);
    };
    switch (alloy) {
        case core::Alloy::Gold24k:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "24k gold"));
        case core::Alloy::Gold22kYellow:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "22k yellow gold"));
        case core::Alloy::Gold18kYellow:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "18k yellow gold"));
        case core::Alloy::Gold18kWhite:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "18k white gold"));
        case core::Alloy::Gold18kRose:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "18k rose gold"));
        case core::Alloy::Gold14kYellow:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "14k yellow gold"));
        case core::Alloy::Gold14kWhite:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "14k white gold"));
        case core::Alloy::Gold14kRose:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "14k rose gold"));
        case core::Alloy::Gold10kYellow:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "10k yellow gold"));
        case core::Alloy::Sterling925:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "Sterling silver 925"));
        case core::Alloy::Platinum950:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "Platinum 950"));
        case core::Alloy::Palladium950:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Alloys", "Palladium 950"));
    }
    return {};
}

}  // namespace lilivy::ui
