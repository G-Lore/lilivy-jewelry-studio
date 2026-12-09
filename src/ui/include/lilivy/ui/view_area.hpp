// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

#include <optional>

#include "lilivy/core/camera.hpp"
#include "lilivy/ui/viewport_grid.hpp"

class QTabBar;

namespace lilivy::ui {

/// The main window's central area: the viewport grid over a tab bar (object
/// name `view_tabs`) whose tabs are Four Views, Perspective, Top, Front and
/// Right. The current tab is the layout: Four Views shows the grid, any
/// other fills the area with that view (`ViewportGrid::set_maximised`).
/// The tab bar follows the grid however it changed, by a double-click in a
/// view, a view's title menu or a command, so it always names the layout
/// shown; the grid's answer to a tab is not taken as a second change.
class ViewArea final : public QWidget {
    Q_OBJECT

public:
    ViewArea();
    ~ViewArea() override = default;

    ViewArea(const ViewArea&) = delete;
    ViewArea& operator=(const ViewArea&) = delete;
    ViewArea(ViewArea&&) = delete;
    ViewArea& operator=(ViewArea&&) = delete;

    /// The viewport grid, a child of the area.
    [[nodiscard]] ViewportGrid& grid() const noexcept { return *grid_; }

    /// The tab bar under the grid, a child of the area.
    [[nodiscard]] QTabBar& tabs() const noexcept { return *tabs_; }

    /// The layout the tab at `index` stands for: none for Four Views, else
    /// the view it fills the area with.
    [[nodiscard]] static std::optional<core::StandardView> layout_of(int index) noexcept;

    /// The index of the tab that stands for `layout` (`layout_of`).
    [[nodiscard]] static int tab_of(std::optional<core::StandardView> layout) noexcept;

private:
    /// Makes the tab bar's current tab the grid's layout.
    void follow_grid();

    // Children of the area, which owns them (Qt parent ownership).
    ViewportGrid* grid_;
    QTabBar* tabs_;
};

}  // namespace lilivy::ui
