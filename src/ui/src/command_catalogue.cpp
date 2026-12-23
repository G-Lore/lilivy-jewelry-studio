// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/command_catalogue.hpp"

#include <QByteArrayView>
#include <QCoreApplication>
#include <QString>

#include <algorithm>
#include <iterator>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lilivy::ui {

using namespace Qt::StringLiterals;

std::string icon_name(std::string_view command) {
    std::string name(command);
    std::ranges::replace(name, ' ', '-');
    return name;
}

QString action_name(std::string_view command) {
    std::string name(command);
    std::ranges::replace(name, ' ', '_');
    return u"cmd_"_s + QString::fromUtf8(QByteArrayView(name));
}

std::vector<RibbonTab> ribbon_tabs() {
    std::vector<RibbonTab> tabs;
    std::ranges::copy_if(kRibbonTabs, std::back_inserter(tabs), [](RibbonTab tab) {
        return std::ranges::any_of(
            kCommands, [tab](const CommandDescriptor& command) { return command.tab == tab; });
    });
    return tabs;
}

QString tab_title(RibbonTab tab) {
    switch (tab) {
        case RibbonTab::Curve:
            return QCoreApplication::translate("lilivy::ui::Ribbon", "Curve");
        case RibbonTab::Surface:
            return QCoreApplication::translate("lilivy::ui::Ribbon", "Surface");
        case RibbonTab::Solid:
            return QCoreApplication::translate("lilivy::ui::Ribbon", "Solid");
        case RibbonTab::Transform:
            return QCoreApplication::translate("lilivy::ui::Ribbon", "Transform");
        case RibbonTab::Gems:
            return QCoreApplication::translate("lilivy::ui::Ribbon", "Gems");
        case RibbonTab::Rings:
            return QCoreApplication::translate("lilivy::ui::Ribbon", "Rings");
        case RibbonTab::Settings:
            return QCoreApplication::translate("lilivy::ui::Ribbon", "Settings");
        case RibbonTab::Render:
            return QCoreApplication::translate("lilivy::ui::Ribbon", "Render");
        case RibbonTab::View:
            return QCoreApplication::translate("lilivy::ui::Ribbon", "View");
    }
    std::unreachable();
}

std::string_view tab_key(RibbonTab tab) noexcept {
    switch (tab) {
        case RibbonTab::Curve:
            return "curve";
        case RibbonTab::Surface:
            return "surface";
        case RibbonTab::Solid:
            return "solid";
        case RibbonTab::Transform:
            return "transform";
        case RibbonTab::Gems:
            return "gems";
        case RibbonTab::Rings:
            return "rings";
        case RibbonTab::Settings:
            return "settings";
        case RibbonTab::Render:
            return "render";
        case RibbonTab::View:
            return "view";
    }
    std::unreachable();
}

}  // namespace lilivy::ui
