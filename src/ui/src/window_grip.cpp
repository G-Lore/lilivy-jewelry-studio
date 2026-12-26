// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/window_grip.hpp"

#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QGuiApplication>
#include <QInputDevice>
#include <QMouseEvent>
#include <QObject>
#include <QPoint>
#include <QWidget>
#include <QWindow>
#include <Qt>

#include <utility>

#include "lilivy/ui/title_bar.hpp"
#include "lilivy/ui/window_frame.hpp"

namespace lilivy::ui {
namespace {

/// The edges that a press on `area` resizes; none but on an edge or a corner.
Qt::Edges edges_of(FrameArea area) {
    switch (area) {
        case FrameArea::Client:
        case FrameArea::Caption:
        case FrameArea::SystemMenu:
        case FrameArea::Minimise:
        case FrameArea::Maximise:
        case FrameArea::Close:
            return {};
        case FrameArea::Left:
            return Qt::LeftEdge;
        case FrameArea::Right:
            return Qt::RightEdge;
        case FrameArea::Top:
            return Qt::TopEdge;
        case FrameArea::Bottom:
            return Qt::BottomEdge;
        case FrameArea::TopLeft:
            return Qt::TopEdge | Qt::LeftEdge;
        case FrameArea::TopRight:
            return Qt::TopEdge | Qt::RightEdge;
        case FrameArea::BottomLeft:
            return Qt::BottomEdge | Qt::LeftEdge;
        case FrameArea::BottomRight:
            return Qt::BottomEdge | Qt::RightEdge;
    }
    std::unreachable();
}

/// The pointer over `edges`, of which there are one or two.
Qt::CursorShape shape_of(Qt::Edges edges) {
    const bool across = edges.testAnyFlags(Qt::LeftEdge | Qt::RightEdge);
    const bool down = edges.testAnyFlags(Qt::TopEdge | Qt::BottomEdge);
    if (across && down) {
        return edges.testFlag(Qt::TopEdge) == edges.testFlag(Qt::LeftEdge) ? Qt::SizeFDiagCursor
                                                                           : Qt::SizeBDiagCursor;
    }
    return across ? Qt::SizeHorCursor : Qt::SizeVerCursor;
}

}  // namespace

WindowGrip::WindowGrip(QWidget& window, TitleBar& bar, SystemGrip system)
    : window_{&window}, bar_{&bar}, system_{std::move(system)} {
    window_->installEventFilter(this);
}

WindowGrip::~WindowGrip() { show_edges({}); }

bool WindowGrip::eventFilter(QObject* watched, QEvent* event) {
    if (watched == window_) {
        // By the time a window is shown it has a native one, which may be
        // another than the last time.
        if (event->type() == QEvent::Show && window_->windowHandle() != nullptr) {
            window_->windowHandle()->installEventFilter(this);
        }
        return false;
    }
    if (refused_) {
        return false;
    }
    if (event->type() == QEvent::Leave) {
        show_edges({});
        return false;
    }
    if (event->type() == QEvent::WindowBlocked) {
        // By a dialog, which has the mouse from now on, the release of a press
        // held here included.
        held_.reset();
        taken_ = false;
        show_edges({});
        return false;
    }
    const auto* const mouse = dynamic_cast<const QMouseEvent*>(event);
    return mouse != nullptr && taken(*mouse);
}

bool WindowGrip::taken(const QMouseEvent& event) {
    switch (event.type()) {
        case QEvent::MouseButtonPress:
            return pressed(event);
        case QEvent::MouseMove:
            return moved(event);
        case QEvent::MouseButtonDblClick:
            return double_clicked();
        case QEvent::MouseButtonRelease:
            return released(event);
        default:
            return false;
    }
}

bool WindowGrip::pressed(const QMouseEvent& event) {
    held_.reset();
    taken_ = false;
    if (event.buttons() != Qt::LeftButton) {
        return false;
    }
    const QPoint point = event.position().toPoint();
    const FrameArea area = area_at(point);
    if (const Qt::Edges edges = edges_of(area)) {
        taken_ = true;
        if (!system_.resize(edges)) {
            refuse(event);
        }
    } else if (area == FrameArea::Caption || area == FrameArea::SystemMenu) {
        // Not a move yet: that takes the pointer from us, and with it the
        // second click of a double-click.
        taken_ = true;
        held_ = point;
    }
    return taken_;
}

bool WindowGrip::moved(const QMouseEvent& event) {
    const QPoint point = event.position().toPoint();
    // Not during a drag of the window's own, which may cross an edge.
    if (event.buttons() == Qt::NoButton) {
        // The system, which moved the window, kept the release to itself.
        held_.reset();
        taken_ = false;
        show_edges(edges_of(area_at(point)));
        return false;
    }
    if (held_.has_value() &&
        (point - *held_).manhattanLength() >= QApplication::startDragDistance()) {
        held_.reset();
        if (!system_.move()) {
            refuse(event);
        }
    }
    return taken_;
}

bool WindowGrip::double_clicked() {
    // Its second press has been here before it.
    if (held_.has_value()) {
        held_.reset();
        bar_->toggle_maximised();
    }
    return taken_;
}

bool WindowGrip::released(const QMouseEvent& event) {
    if (event.button() != Qt::LeftButton) {
        return false;
    }
    held_.reset();
    return std::exchange(taken_, false);
}

FrameArea WindowGrip::area_at(QPoint point) const {
    FrameLayout layout = bar_->frame_layout();
    layout.border = window_->isMaximized() || window_->isFullScreen() ? 0 : kEdge;
    return hit_area(layout, point);
}

void WindowGrip::show_edges(Qt::Edges edges) {
    if (!edges) {
        if (std::exchange(pointer_changed_, false)) {
            QGuiApplication::restoreOverrideCursor();
        }
        return;
    }
    const QCursor cursor(shape_of(edges));
    // Over the cursors of the widgets under it, which keep theirs.
    if (std::exchange(pointer_changed_, true)) {
        QGuiApplication::changeOverrideCursor(cursor);
    } else {
        QGuiApplication::setOverrideCursor(cursor);
    }
}

void WindowGrip::refuse(const QMouseEvent& event) {
    // Qt asks most window managers for the mouse alone: a touch says nothing
    // of what they do for it.
    if (event.deviceType() == QInputDevice::DeviceType::TouchScreen) {
        return;
    }
    refused_ = true;
    show_edges({});
    system_.refused();
}

}  // namespace lilivy::ui
