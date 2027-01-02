// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QPoint>
#include <Qt>

#include <functional>
#include <optional>
#include <set>
#include <utility>

#include "lilivy/ui/window_frame.hpp"

class QEvent;
class QMouseEvent;
class QTouchEvent;
class QWidget;

namespace lilivy::ui {

class TitleBar;

/// What a frameless window asks of the system, which moves and resizes it
/// under the pointer from then on until the button is released.
struct SystemGrip {
    /// Each returns whether the system does it.
    std::function<bool()> move;
    std::function<bool(Qt::Edges)> resize;
    /// Called the first time that either is refused to the mouse.
    std::function<void()> refused;
};

/// The fingers on the screen, over any window of the application's, whether or
/// not a widget takes the touch. One on a touchpad is the mouse's.
class TouchWatch final : public QObject {
public:
    /// Watches from now on: a finger already down is not known of.
    TouchWatch();

    [[nodiscard]] bool touched() const noexcept { return !down_.empty(); }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void follow(const QTouchEvent& event);

    /// Each point that is down: its screen's number, and its own there.
    std::set<std::pair<qint64, int>> down_;
};

/// Moves and resizes a window that draws its own frame where the system
/// leaves all of it to us (ADR030): on Linux, where the window is frameless.
///
/// It sees the mouse before the window's widgets do, on the native window,
/// and asks `hit_area` what is under it. A drag from the bar moves the window
/// and a double-click there maximises or restores it, its icon included; a
/// press within `kEdge` of the window's edge resizes it, over whatever lies
/// there, and the pointer says so. All else is left to the widgets, and so is
/// everything once the system has refused. While a menu is open the mouse is
/// the menu's: Qt sends none of it here.
class WindowGrip final : public QObject {
public:
    /// How deep the edges resize the window, in pixels.
    static constexpr int kEdge = 5;

    /// The grip of `window` by `bar`, both of which outlive its use.
    WindowGrip(QWidget& window, TitleBar& bar, SystemGrip system);
    /// Gives the pointer back its shape.
    ~WindowGrip() override;

    WindowGrip(const WindowGrip&) = delete;
    WindowGrip& operator=(const WindowGrip&) = delete;
    WindowGrip(WindowGrip&&) = delete;
    WindowGrip& operator=(WindowGrip&&) = delete;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    // Each returns whether the event is the frame's, not to be passed on.
    [[nodiscard]] bool taken(const QMouseEvent& event);
    [[nodiscard]] bool pressed(const QMouseEvent& event);
    [[nodiscard]] bool moved(const QMouseEvent& event);
    [[nodiscard]] bool double_clicked();
    [[nodiscard]] bool released(const QMouseEvent& event);

    [[nodiscard]] FrameArea area_at(QPoint point) const;
    /// Shows that `edges` resize, or, with none, the pointer's own shape.
    void show_edges(Qt::Edges edges);
    /// Ends the grip: the system did not do what `event` asked for. Not for a
    /// touch, nor while a finger is down, which say nothing of the mouse.
    void refuse(const QMouseEvent& event);

    QWidget* window_;  // Not owned: the grip's parent, or its parent's.
    TitleBar* bar_;    // Not owned: the window's.
    SystemGrip system_;
    TouchWatch touches_;
    /// Where the bar was pressed, while that may still become a drag.
    std::optional<QPoint> held_;
    /// Whether the press now held was the frame's: its release is too.
    bool taken_ = false;
    bool pointer_changed_ = false;
    bool refused_ = false;
};

}  // namespace lilivy::ui
