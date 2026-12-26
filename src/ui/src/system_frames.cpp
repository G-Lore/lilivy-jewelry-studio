// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/system_frames.hpp"

#include <QApplication>
#include <QEvent>
#include <QObject>
#include <QWidget>
#include <Qt>

#include <utility>

#include "lilivy/ui/theme.hpp"

namespace lilivy::ui {
namespace {

/// Whether the system draws a frame for `widget`, or at least its border.
bool has_system_frame(const QWidget& widget) {
    return widget.isWindow() &&
           (widget.windowType() == Qt::Window || widget.windowType() == Qt::Dialog) &&
           // Set on the widget behind a dialog of the system's own.
           !widget.testAttribute(Qt::WA_DontShowOnScreen);
}

}  // namespace

SystemFrames::SystemFrames(QApplication& app, Colour colour) : colour_{std::move(colour)} {
    app.installEventFilter(this);
}

bool SystemFrames::eventFilter(QObject* watched, QEvent* event) {
    // Every event of the application comes by here: its type is asked first.
    const bool shown = event->type() == QEvent::Show;
    if (shown || event->type() == QEvent::PaletteChange) {
        const auto* const widget = qobject_cast<const QWidget*>(watched);
        // One not shown is coloured when it is.
        if (widget != nullptr && (shown || widget->isVisible()) && has_system_frame(*widget)) {
            colour_(*widget, {.caption = qcolour(Token::BgRaised),
                              .text = qcolour(Token::TextSecondary),
                              .border = qcolour(Token::BorderSubtle)});
        }
    }
    return false;
}

}  // namespace lilivy::ui
