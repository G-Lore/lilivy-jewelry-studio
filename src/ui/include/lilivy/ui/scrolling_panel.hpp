// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QScrollArea>
#include <QSize>

class QEvent;
class QObject;
class QWidget;

namespace lilivy::ui {

/// A dock's content that scrolls up and down where the dock is too low for it,
/// and is never narrower than what it holds: it has no bar to scroll sideways,
/// so what did not fit would be cut, and texts are longer in some languages.
class ScrollingPanel : public QScrollArea {
    Q_OBJECT

public:
    ScrollingPanel();

    [[nodiscard]] QSize minimumSizeHint() const override;

protected:
    /// Keeps the wheel, turned to scroll the panel, from changing `field`, a
    /// combo box or a spin box. An open list is another widget, and scrolls.
    void keep_from_wheel(QWidget& field);

    /// Passes on that what it holds is laid out anew, and may ask for more width.
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
};

}  // namespace lilivy::ui
