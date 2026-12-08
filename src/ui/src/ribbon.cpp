// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/ribbon.hpp"

#include <QAction>
#include <QByteArrayView>
#include <QSettings>
#include <QSize>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QString>
#include <QTabBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>
#include <QtLogging>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <utility>

#include "lilivy/ui/command_actions.hpp"
#include "lilivy/ui/command_catalogue.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/make_child.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// Where the current tab is kept.
constexpr auto kTabSetting = "ribbon/tab";

QString key_of(RibbonTab tab) { return QString::fromUtf8(QByteArrayView(tab_key(tab))); }

}  // namespace

Ribbon::Ribbon(const CommandActions& actions)
    : tabs_{&make_child<QTabBar>(*this)},
      pages_{&make_child<QStackedWidget>(*this)},
      shown_{ribbon_tabs()} {
    setObjectName(u"ribbon"_s);
    // A plain widget draws no background of its own, which the style
    // sheet's `#ribbon` rule needs.
    setAttribute(Qt::WA_StyledBackground);
    tabs_->setObjectName(u"ribbon_tabs"_s);
    tabs_->setDrawBase(false);
    tabs_->setExpanding(false);
    tabs_->setFocusPolicy(Qt::TabFocus);

    for (const RibbonTab tab : shown_) {
        tabs_->addTab(tab_title(tab));
        auto& page = make_child<QToolBar>(*pages_);
        page.setObjectName(u"ribbon_"_s + key_of(tab));
        page.setIconSize(QSize(kRibbonIconSize, kRibbonIconSize));
        page.setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        page.setMovable(false);
        page.setFloatable(false);
        std::optional<std::uint8_t> group;
        for (const CommandDescriptor& command : kCommands) {
            if (command.tab != tab) {
                continue;
            }
            if (group && *group != command.group) {
                page.addSeparator();
            }
            group = command.group;
            QAction* action = actions.action(command.name);
            if (action == nullptr) {
                qFatal("The command '%s' has no action", std::string(command.name).c_str());
                std::unreachable();  // qFatal does not return, which MSVC cannot see.
            }
            page.addAction(action);
            // Reachable by Tab and run by Space, but a click leaves the
            // focus where it was: in the command line, as a rule.
            if (QWidget* button = page.widgetForAction(action); button != nullptr) {
                button->setFocusPolicy(Qt::TabFocus);
            }
        }
        pages_->addWidget(&page);
    }

    auto& column = make_child<QVBoxLayout>(*this);
    setLayout(&column);
    column.setContentsMargins(0, 0, 0, 0);
    column.setSpacing(0);
    column.addWidget(tabs_);
    column.addWidget(pages_);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    const QString kept = QSettings().value(kTabSetting).toString();
    const auto found =
        std::ranges::find_if(shown_, [&kept](RibbonTab tab) { return key_of(tab) == kept; });
    if (found != shown_.end()) {
        const auto index = static_cast<int>(std::distance(shown_.begin(), found));
        tabs_->setCurrentIndex(index);
        pages_->setCurrentIndex(index);
    }
    connect(tabs_, &QTabBar::currentChanged, this, &Ribbon::tab_changed);
}

RibbonTab Ribbon::current_tab() const {
    const int index = tabs_->currentIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= shown_.size()) {
        qFatal("The ribbon has no tab");  // A row of `kCommands` names one.
        std::unreachable();               // qFatal does not return, which MSVC cannot see.
    }
    return shown_.at(static_cast<std::size_t>(index));
}

void Ribbon::tab_changed(int index) {
    if (index < 0) {
        return;
    }
    pages_->setCurrentIndex(index);
    QSettings().setValue(kTabSetting, key_of(shown_.at(static_cast<std::size_t>(index))));
}

}  // namespace lilivy::ui
