// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QElapsedTimer>
#include <QString>
#include <QWidget>

#include <cstddef>
#include <vector>

class QLabel;
class QListWidget;
class QListWidgetItem;

namespace lilivy::ui {

class CommandActions;
class CommandPanel;

/// How many commands the Recent dock lists.
inline constexpr std::size_t kRecentCommands = 12;

/// The Recent dock's content: the last `kRecentCommands` distinct commands
/// run, newest first (object name `recent_list`), each with its action's
/// icon and label, however it was entered (`CommandPanel::command_started`).
/// A click on one, or Enter, runs it again through its action, as its
/// button would; a double-click runs it once, though the first click has
/// moved it to the top.
/// Before any has run, it says how it fills (`recent_empty`).
class RecentCommandsPanel final : public QWidget {
    Q_OBJECT

public:
    /// `panel` and `actions` must outlive the panel.
    RecentCommandsPanel(const CommandPanel& panel, const CommandActions& actions);

    /// The commands listed, by full name, newest first.
    [[nodiscard]] const std::vector<QString>& names() const noexcept { return names_; }

private:
    void started(const QString& name);
    /// Runs `item`'s command again, through its action.
    void run_item(const QListWidgetItem* item);
    /// Shows `names_`, changing the items in place: one being clicked is
    /// never deleted under its own signal.
    void show_names();

    const CommandActions* actions_;  // Not owned; outlives the panel.
    // Children of the panel, which owns them (Qt parent ownership).
    QListWidget* list_;
    QLabel* empty_;
    std::vector<QString> names_;
    /// When the list last ran a command: a second run within the
    /// double-click interval is the same gesture, and is ignored.
    QElapsedTimer last_run_;
};

}  // namespace lilivy::ui
