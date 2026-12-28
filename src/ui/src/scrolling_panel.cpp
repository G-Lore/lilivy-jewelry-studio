// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/scrolling_panel.hpp"

#include <QAbstractSpinBox>
#include <QComboBox>
#include <QEvent>
#include <QFrame>
#include <QObject>
#include <QScrollArea>
#include <QScrollBar>
#include <QSize>
#include <QWidget>

#include <algorithm>

namespace lilivy::ui {

ScrollingPanel::ScrollingPanel() {
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

QSize ScrollingPanel::minimumSizeHint() const {
    QSize least = QScrollArea::minimumSizeHint();
    if (widget() != nullptr) {
        least.setWidth(std::max(least.width(), widget()->minimumSizeHint().width() +
                                                   verticalScrollBar()->sizeHint().width()));
    }
    return least;
}

void ScrollingPanel::keep_from_wheel(QWidget& field) { field.installEventFilter(this); }

bool ScrollingPanel::event(QEvent* event) {
    if (event->type() == QEvent::LayoutRequest) {
        updateGeometry();
    }
    return QScrollArea::event(event);
}

bool ScrollingPanel::eventFilter(QObject* watched, QEvent* event) {
    // Ignored, it goes on to the panel, which scrolls.
    if (event->type() == QEvent::Wheel && (qobject_cast<QComboBox*>(watched) != nullptr ||
                                           qobject_cast<QAbstractSpinBox*>(watched) != nullptr)) {
        event->ignore();
        return true;
    }
    return QScrollArea::eventFilter(watched, event);
}

}  // namespace lilivy::ui
