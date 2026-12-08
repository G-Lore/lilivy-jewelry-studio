// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QScrollArea>
#include <QSize>

#include <variant>
#include <vector>

class QFrame;
class QResizeEvent;
class QToolButton;

namespace lilivy::ui {

class CommandActions;

/// How wide a Quick Commands button is, and how tall: 20 px icons with room
/// around them.
inline constexpr int kQuickButtonSize = 28;

/// The Quick Commands dock's content: one icon button per command whose row
/// is on Quick Commands, in `kCommands` order, each showing its command's
/// action (`QToolButton::setDefaultAction`). The buttons stand in a grid as
/// many columns wide as the panel's width holds, four at the dock's first
/// width, re-flowed when it changes, with a divider (object name
/// `quick_divider`) wherever the commands' ribbon tab changes. A panel too
/// short for them scrolls.
///
/// The buttons take the focus by Tab, never by a click, as the ribbon's do.
class QuickCommandsPanel final : public QScrollArea {
    Q_OBJECT

public:
    /// `actions` must outlive the panel.
    explicit QuickCommandsPanel(const CommandActions& actions);

    /// How many columns the buttons stand in.
    [[nodiscard]] int columns() const noexcept { return columns_; }

    /// Four columns wide.
    [[nodiscard]] QSize sizeHint() const override;

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    /// Places the buttons and dividers for the viewport's width.
    void reflow();

    // The scroll area owns `content_`, and `content_` the items (Qt parent
    // ownership).
    QWidget* content_;
    /// The buttons and, before the first button of each tab after the
    /// first, a divider; in order.
    std::vector<std::variant<QToolButton*, QFrame*>> items_;
    int columns_ = 0;
};

}  // namespace lilivy::ui
