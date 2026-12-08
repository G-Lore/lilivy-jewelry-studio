// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/quick_commands_panel.hpp"

#include <QAction>
#include <QFrame>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSize>
#include <QToolButton>
#include <QWidget>
#include <QtLogging>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <variant>

#include "lilivy/ui/command_actions.hpp"
#include "lilivy/ui/command_catalogue.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/make_child.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

// The grid's spacing: around its edge, between buttons, and around a
// divider (the plan's 2 / 4 / 6 px scale).
constexpr int kMargin = 4;
constexpr int kGap = 2;
constexpr int kDividerSpace = 6;
// The columns at the dock's first width.
constexpr int kFirstColumns = 4;

/// The width `columns` columns of buttons take, margins included.
constexpr int width_of(int columns) {
    return (2 * kMargin) + (columns * kQuickButtonSize) + ((columns - 1) * kGap);
}

}  // namespace

QuickCommandsPanel::QuickCommandsPanel(const CommandActions& actions)
    : content_{&make_child<QWidget>(*this)} {
    setObjectName(u"quick_commands"_s);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    content_->setObjectName(u"quick_content"_s);

    std::optional<std::optional<RibbonTab>> section;
    for (const CommandDescriptor& command : kCommands) {
        if (!command.quick) {
            continue;
        }
        if (section && *section != command.tab) {
            auto& divider = make_child<QFrame>(*content_);
            divider.setObjectName(u"quick_divider"_s);
            // A 1 px line, drawn by the style sheet's `#quick_divider`.
            divider.setFrameShape(QFrame::NoFrame);
            items_.emplace_back(&divider);
        }
        section = command.tab;
        QAction* action = actions.action(command.name);
        if (action == nullptr) {
            qFatal("The command '%s' has no action", std::string(command.name).c_str());
            std::unreachable();  // qFatal does not return, which MSVC cannot see.
        }
        auto& button = make_child<QToolButton>(*content_);
        button.setDefaultAction(action);
        button.setIconSize(QSize(kPanelIconSize, kPanelIconSize));
        button.setFixedSize(kQuickButtonSize, kQuickButtonSize);
        button.setToolButtonStyle(Qt::ToolButtonIconOnly);
        button.setProperty("icon_button", true);
        button.setAutoRaise(true);
        // Reachable by Tab and run by Space, but a click leaves the focus
        // where it was: in the command line, as a rule.
        button.setFocusPolicy(Qt::TabFocus);
        items_.emplace_back(&button);
    }
    // The scroll area owns its widget from here on.
    setWidget(content_);
    reflow();
}

QSize QuickCommandsPanel::sizeHint() const {
    const int frame = 2 * frameWidth();
    return {width_of(kFirstColumns) + frame, QScrollArea::sizeHint().height()};
}

void QuickCommandsPanel::resizeEvent(QResizeEvent* event) {
    QScrollArea::resizeEvent(event);
    reflow();
}

void QuickCommandsPanel::reflow() {
    const int width = viewport()->width();
    columns_ = std::max(1, (width - (2 * kMargin) + kGap) / (kQuickButtonSize + kGap));
    int column = 0;
    int y = kMargin;
    for (const auto& item : items_) {
        if (const auto* divider = std::get_if<QFrame*>(&item)) {
            // A divider ends the row it follows, and starts a new one.
            if (column > 0) {
                y += kQuickButtonSize;
                column = 0;
            }
            y += kDividerSpace;
            (*divider)->setGeometry(kMargin, y, std::max(1, width - (2 * kMargin)), 1);
            y += 1 + kDividerSpace;
            continue;
        }
        const auto* button = std::get_if<QToolButton*>(&item);
        if (button == nullptr) {
            continue;  // Every item is a divider or a button.
        }
        if (column == columns_) {
            y += kQuickButtonSize + kGap;
            column = 0;
        }
        (*button)->move(kMargin + (column * (kQuickButtonSize + kGap)), y);
        ++column;
    }
    if (column > 0) {
        y += kQuickButtonSize;
    }
    content_->setMinimumHeight(y + kMargin);
}

}  // namespace lilivy::ui
