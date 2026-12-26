// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QIcon>
#include <QRect>
#include <QString>
#include <QWidget>

#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/window_frame.hpp"

class QAbstractButton;
class QEvent;
class QMenuBar;
class QObject;
class QPaintEvent;

namespace lilivy::ui {

/// The one bar at the top of a window that draws its own frame (ADR030):
/// the application's icon, the window's menus (`menus`, the menu bar's object
/// name), the window's title, and the buttons that minimise (`minimise`),
/// maximise or restore (`maximise`) and close it (`close`). It follows the
/// window's title and its unsaved mark, its state, and whether it is active:
/// an inactive window's bar is written in the tertiary text colour.
///
/// The title is centred in the bar, moves aside for the menus when they reach
/// it, and is then cut short in its middle, so that the unsaved mark near its
/// end still shows.
///
/// Set with `QMainWindow::setMenuWidget`. Nothing may call
/// `QMainWindow::menuBar()` after that: it would put an empty menu bar in
/// this one's place, and delete it.
///
/// It moves and resizes nothing itself: `frame_layout` says where its parts
/// are, and what does (`WindowGrip`, or the system through the platform's
/// code) asks `hit_area` what each point is.
class TitleBar final : public QWidget {
    Q_OBJECT

public:
    /// The bar of `window`, which it is to be a child of. `icons` is read
    /// here only.
    TitleBar(QWidget& window, const IconSet& icons);

    /// Where the window's menus go.
    [[nodiscard]] QMenuBar& menu_bar() const noexcept { return *menus_; }

    /// Where the bar's parts are in its window, in the window's own
    /// coordinates; `window` the window's rectangle, `border` 0.
    [[nodiscard]] FrameLayout frame_layout() const;

    /// The title as it is drawn: with a `*` while the window is modified, and
    /// cut short if it has to be; empty when there is no room for any.
    [[nodiscard]] QString shown_title() const;

    /// Where the title is drawn, in the bar's coordinates.
    [[nodiscard]] QRect title_rect() const;

    /// Draws Maximise as hovered or pressed. For the platform's code: where
    /// the system is told that the button is its own (Windows' snap layouts
    /// open from it), Qt sees no mouse over it.
    void show_maximise(bool hovered, bool pressed);

    /// Whether Maximise is drawn as pressed.
    [[nodiscard]] bool maximise_pressed() const;

    /// Maximises or restores the window, as its button does.
    void toggle_maximised();

    /// Shows the menus alone from now on, as a menu bar does: for a window
    /// that goes back to the system's frame, which has the rest.
    void show_only_menus();

protected:
    void paintEvent(QPaintEvent* event) override;
    /// Follows the window's title, mark, state and activation.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void follow_activation();
    void follow_state();
    /// The whole title, with its mark.
    [[nodiscard]] QString full_title() const;
    /// Where a title may be: from the menus to the buttons.
    [[nodiscard]] QRect title_room() const;

    QWidget* window_;  // Not owned: the bar's parent, or its parent's.
    QIcon icon_;
    QIcon maximise_icon_;
    QIcon restore_icon_;
    // Children of the bar, which owns them (Qt parent ownership).
    QMenuBar* menus_;
    QAbstractButton* minimise_;
    QAbstractButton* maximise_;
    QAbstractButton* close_;
    bool only_menus_ = false;
};

}  // namespace lilivy::ui
