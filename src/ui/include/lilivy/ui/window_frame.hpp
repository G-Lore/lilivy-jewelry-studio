// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QPoint>
#include <QRect>
#include <QStringView>

#include <cstdint>

namespace lilivy::ui {

/// What a point of a window that draws its own frame (ADR030) is to the
/// system: what a press there moves, resizes or opens.
enum class FrameArea : std::uint8_t {
    Client,      ///< The window's own: its contents, and the menus in the bar.
    Caption,     ///< The bar itself: moves the window, and a double-click maximises it.
    SystemMenu,  ///< The bar's icon: the system's menu on Windows, `Caption` on Linux.
    Minimise,
    Maximise,  ///< Restore, while the window is maximised.
    Close,
    Left,
    Right,
    Top,
    Bottom,
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
};

/// Where the parts of a window's frame are, all in one system of
/// coordinates and one unit, whichever: the answer is only as fine.
struct FrameLayout {
    QRect window;    ///< The whole window, any border that is not drawn included.
    int border = 0;  ///< How deep inside `window` its edges resize it; 0 for not at all.
    QRect bar;       ///< The title bar.
    QRect icon;
    QRect menus;
    QRect minimise;
    QRect maximise;
    QRect close;
};

/// What `point` is in a window laid out as `layout`. The edges come before
/// what is under them, a corner before its two edges (it reaches twice as far
/// along them as they are deep, so that it can be hit), and what is in the
/// bar before the bar. A point outside the window is `Client`.
[[nodiscard]] FrameArea hit_area(const FrameLayout& layout, QPoint point) noexcept;

/// The setting (`QSettings`) that says who draws the main window's frame:
/// `system`, or anything else, none included, for us.
inline constexpr QStringView kFrameSetting = u"window/frame";

/// Whether the main window draws its own frame, by `kFrameSetting`. Only on
/// Windows and Linux: elsewhere the system draws it.
[[nodiscard]] bool draws_own_frame();

}  // namespace lilivy::ui
