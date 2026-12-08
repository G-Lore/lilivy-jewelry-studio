// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

#include <vector>

#include "lilivy/ui/command_catalogue.hpp"

class QStackedWidget;
class QTabBar;
class QToolBar;

namespace lilivy::ui {

class CommandActions;

/// The ribbon (object name `ribbon`): a tab bar (`ribbon_tabs`) over one
/// page per tab, each a `QToolBar` (`ribbon_<tab>`, `ribbon_solid`) of the
/// commands whose row names that tab, 32 px icons with the label under
/// them, a divider wherever a row's group changes. A tab is shown if and
/// only if a row names it (`ribbon_tabs()`). A page too narrow for its
/// buttons lists the rest under its tool bar's overflow chevron.
///
/// The buttons run the commands' actions (`CommandActions`). They take the
/// focus by Tab, never by a click, so a click leaves the typing where it was.
/// The current tab is kept with `QSettings` (`ribbon/tab`, the tab's key).
class Ribbon final : public QWidget {
    Q_OBJECT

public:
    /// `actions` must outlive the ribbon.
    explicit Ribbon(const CommandActions& actions);

    /// The tab shown.
    [[nodiscard]] RibbonTab current_tab() const;

private:
    void tab_changed(int index);

    // Children of the ribbon, which owns them.
    QTabBar* tabs_;
    QStackedWidget* pages_;
    std::vector<RibbonTab> shown_;  // The tabs, by index.
};

}  // namespace lilivy::ui
