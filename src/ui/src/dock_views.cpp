// SPDX-License-Identifier: GPL-3.0-or-later
#include "dock_views.hpp"

#include <kddockwidgets/core/Group.h>

#include <QColor>
#include <QPainter>
#include <QRect>
#include <QWidget>

#include "lilivy/ui/theme.hpp"

namespace lilivy::ui::detail {
namespace {

/// A one-pixel `border.subtle` line just inside `widget`'s edge. Four filled
/// rectangles, not a pen's outline: at a fractional pixel ratio (150 %) a pen
/// leaves the last device pixels of the right and the bottom edge bare.
void paint_border(QWidget& widget) {
    QPainter painter(&widget);
    const QColor line = qcolour(Token::BorderSubtle);
    const int width = widget.width();
    const int height = widget.height();
    painter.fillRect(0, 0, width, 1, line);
    painter.fillRect(0, height - 1, width, 1, line);
    painter.fillRect(0, 0, 1, height, line);
    painter.fillRect(width - 1, 0, 1, height, line);
}

}  // namespace

void ThemedGroup::paintEvent(QPaintEvent* /*event*/) {
    if (!group()->isFloating()) {
        paint_border(*this);
    }
}

void ThemedStack::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.fillRect(QWidget::rect().adjusted(1, 0, -1, -1), qcolour(Token::BgPanel));
}

void ThemedFloatingWindow::paintEvent(QPaintEvent* /*event*/) { paint_border(*this); }

}  // namespace lilivy::ui::detail
