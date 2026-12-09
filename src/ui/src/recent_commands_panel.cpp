// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/recent_commands_panel.hpp"

#include <QAction>
#include <QApplication>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QSize>
#include <QString>
#include <QStyle>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "lilivy/ui/command_actions.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/make_child.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

}  // namespace

RecentCommandsPanel::RecentCommandsPanel(const CommandPanel& panel, const CommandActions& actions)
    : actions_{&actions},
      list_{&make_child<QListWidget>(*this)},
      empty_{&make_child<QLabel>(*this, tr("Commands you run appear here."))} {
    // Installed at once: a layout not yet on its widget takes the widget
    // for a parent layout.
    auto& column = make_child<QVBoxLayout>(*this);
    setLayout(&column);
    column.addWidget(empty_);
    column.addWidget(list_);
    list_->setObjectName(u"recent_list"_s);
    list_->setIconSize(QSize(kPanelIconSize, kPanelIconSize));
    list_->setFocusPolicy(Qt::TabFocus);
    empty_->setObjectName(u"recent_empty"_s);
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setWordWrap(true);

    connect(&panel, &CommandPanel::command_started, this, &RecentCommandsPanel::started);
    // Enter on an item, or a click: a style that activates an item on a
    // single click sends both for one click, so listen to the one there.
    connect(list_, &QListWidget::itemActivated, this, &RecentCommandsPanel::run_item);
    if (style()->styleHint(QStyle::SH_ItemView_ActivateItemOnSingleClick, nullptr, list_) == 0) {
        connect(list_, &QListWidget::itemClicked, this, &RecentCommandsPanel::run_item);
    }
    show_names();
}

void RecentCommandsPanel::started(const QString& name) {
    std::erase(names_, name);
    names_.insert(names_.begin(), name);
    if (names_.size() > kRecentCommands) {
        names_.resize(kRecentCommands);
    }
    show_names();
    // The command just run is the current row, for Enter to run again.
    list_->setCurrentRow(0);
}

void RecentCommandsPanel::run_item(const QListWidgetItem* item) {
    if (item == nullptr) {
        return;
    }
    // Running a command moves it to the top, rewriting the rows: what a
    // double-click's second half then lands on is another command.
    if (last_run_.isValid() && last_run_.elapsed() < QApplication::doubleClickInterval()) {
        return;
    }
    const std::string name = item->data(Qt::UserRole).toString().toStdString();
    if (QAction* action = actions_->action(name); action != nullptr && action->isEnabled()) {
        action->trigger();
        last_run_.start();
    }
}

void RecentCommandsPanel::show_names() {
    // The list only grows: there are never more names than items to drop.
    while (static_cast<std::size_t>(list_->count()) < names_.size()) {
        list_->addItem(QString{});
    }
    for (std::size_t index = 0; index < names_.size(); ++index) {
        QListWidgetItem* item = list_->item(static_cast<int>(index));
        const QString& name = names_.at(index);
        const QAction* action = actions_->action(name.toStdString());
        item->setText(action != nullptr ? action->text() : name);
        item->setIcon(action != nullptr ? action->icon() : QIcon{});
        item->setToolTip(action != nullptr ? action->toolTip() : QString{});
        item->setData(Qt::UserRole, name);
    }
    empty_->setVisible(names_.empty());
    list_->setVisible(!names_.empty());
}

}  // namespace lilivy::ui
