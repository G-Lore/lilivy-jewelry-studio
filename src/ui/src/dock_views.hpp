// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <kddockwidgets/qtwidgets/views/FloatingWindow.h>
#include <kddockwidgets/qtwidgets/views/Group.h>
#include <kddockwidgets/qtwidgets/views/Stack.h>

class QPaintEvent;

/// KDDockWidgets' own views of a dock, drawn in the theme's colours. The
/// library draws its borders in greys written in its code, and leaves a
/// dock's body to the style, which lightens the palette's: neither can be
/// reached by a palette or a style sheet. Each of these replaces only the
/// painting, and reads its colours as it paints (ADR029).
namespace lilivy::ui::detail {

/// A dock's frame, or that of a set of tabbed docks: a `border.subtle` line
/// around it. One alone in a floating window has none: the window draws it.
class ThemedGroup final : public KDDockWidgets::QtWidgets::Group {
public:
    using Group::Group;

protected:
    void paintEvent(QPaintEvent* event) override;
};

/// What holds a dock's contents and, for tabbed docks, their tabs: filled
/// with `bg.panel`, as the contents are, but for the outermost pixels, where
/// the line of the group under it shows.
class ThemedStack final : public KDDockWidgets::QtWidgets::Stack {
public:
    using Stack::Stack;

protected:
    void paintEvent(QPaintEvent* event) override;
};

/// The window of a floating dock: a `border.subtle` line around it.
class ThemedFloatingWindow final : public KDDockWidgets::QtWidgets::FloatingWindow {
public:
    using FloatingWindow::FloatingWindow;

protected:
    void paintEvent(QPaintEvent* event) override;
};

}  // namespace lilivy::ui::detail
