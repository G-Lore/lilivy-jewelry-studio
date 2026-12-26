// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QObject>

#include <functional>

class QApplication;
class QEvent;
class QWidget;

namespace lilivy::ui {

/// The colours of a frame that the system draws.
struct FrameColours {
    QColor caption;
    QColor text;
    QColor border;
};

/// Has the frames the system draws take the current theme's colours, those of
/// our own title bar (ADR030): of every window with a frame, a dialog above
/// all, each time it is shown and when the theme changes while it is. Not of
/// floating docks, tool windows whose frame KDDockWidgets draws, nor of the
/// system's own dialogs.
class SystemFrames final : public QObject {
public:
    /// Gives a window's frame its colours.
    using Colour = std::function<void(const QWidget&, const FrameColours&)>;

    /// Watches all windows of `app`, which it is to be a child of.
    SystemFrames(QApplication& app, Colour colour);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    Colour colour_;
};

}  // namespace lilivy::ui
