// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/gem_titles.hpp"

#include <QCoreApplication>
#include <QString>
#include <QtGlobal>

#include <format>
#include <string>

#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"

namespace lilivy::ui {
namespace {

constexpr const char* kContext = "lilivy::ui::Gems";

/// The English title of `cut`, marked where it stands so that lupdate
/// finds it.
const char* cut_source(core::Cut cut) {
    switch (cut) {
        case core::Cut::RoundBrilliant:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Round");
        case core::Cut::Oval:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Oval");
        case core::Cut::Pear:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Pear");
        case core::Cut::Marquise:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Marquise");
        case core::Cut::Cushion:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Cushion");
        case core::Cut::Heart:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Heart");
        case core::Cut::Emerald:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Emerald cut");
        case core::Cut::Asscher:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Asscher");
        case core::Cut::Baguette:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Baguette");
        case core::Cut::Princess:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Princess");
        case core::Cut::RoundCabochon:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Round cabochon");
        case core::Cut::OvalCabochon:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Oval cabochon");
    }
    return "";
}

/// The English title of `material`, marked as `cut_source`'s are.
const char* material_source(core::GemMaterial material) {
    switch (material) {
        case core::GemMaterial::Diamond:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Diamond");
        case core::GemMaterial::Moissanite:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Moissanite");
        case core::GemMaterial::CubicZirconia:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Cubic zirconia");
        case core::GemMaterial::Ruby:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Ruby");
        case core::GemMaterial::Sapphire:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Sapphire");
        case core::GemMaterial::Emerald:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Emerald");
        case core::GemMaterial::Aquamarine:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Aquamarine");
        case core::GemMaterial::Spinel:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Spinel");
        case core::GemMaterial::Topaz:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Topaz");
        case core::GemMaterial::Quartz:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Quartz");
        case core::GemMaterial::Garnet:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Garnet");
        case core::GemMaterial::Tourmaline:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Tourmaline");
        case core::GemMaterial::Peridot:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Peridot");
        case core::GemMaterial::Tanzanite:
            return QT_TRANSLATE_NOOP("lilivy::ui::Gems", "Tanzanite");
    }
    return "";
}

}  // namespace

QString cut_title(core::Cut cut) { return QCoreApplication::translate(kContext, cut_source(cut)); }

QString gem_material_title(core::GemMaterial material) {
    return QCoreApplication::translate(kContext, material_source(material));
}

std::string gem_object_name(const core::Gem& gem) {
    const core::GemSize& size = gem.size();
    const std::string measure =
        size.is_diameter()
            ? std::format("{:.2f} mm", size.length().value())
            : std::format("{:.2f} x {:.2f} mm", size.length().value(), size.width().value());
    return std::format("{} {} {}", cut_source(gem.cut()), measure, material_source(gem.material()));
}

}  // namespace lilivy::ui
