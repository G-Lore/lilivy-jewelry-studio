// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QString>

#include <string_view>
#include <vector>

#include "lilivy/ui/command_catalogue.hpp"
#include "lilivy/ui/icons.hpp"

class QAction;

namespace lilivy::ui {

class CommandPanel;
class DocumentController;

/// One `QAction` per row of `kCommands`, the actions the ribbon, the Quick
/// Commands dock and the Edit menu's Delete all show (ADR019).
///
/// Each has the row's label, its icon (`icon_name`, where the row has a
/// button), the object name `action_name` gives (`cmd_sweep_one`), and a
/// tooltip that teaches the typed command: "**Label** (`name`)" over the
/// row's sentence. Triggered, one whose command has a form (`form_of`) asks
/// for it (`form_asked`) and runs nothing: the form does (ADR033). Any other
/// runs its command by name through the command line (`CommandPanel::run`), so
/// the prompts and errors are where a typed command's are, and then emits
/// `triggered`. It is enabled by what its row needs (`Needs`), after every
/// change to the document and the selection.
///
/// A `QObject` with no parent of its own: the main window owns it, and it
/// owns its actions. `panel`, `document` and `icons` must outlive it.
class CommandActions final : public QObject {
    Q_OBJECT

public:
    CommandActions(CommandPanel& panel, const DocumentController& document, const IconSet& icons);

    /// The action of the command named `name`; null if no row names it.
    [[nodiscard]] QAction* action(std::string_view name) const;

Q_SIGNALS:
    /// One of the actions ran its command, `name`.
    void triggered(const QString& name);

    /// The action of the command `name`, which has a form, was triggered.
    void form_asked(const QString& name);

private:
    /// An action, and what its row says about it.
    struct Entry {
        std::string_view name;
        Needs needs;
        QAction* action;  // A child of this object, which owns it.
    };

    void update_enabled();

    const DocumentController* document_;  // Not owned; outlives this.
    std::vector<Entry> actions_;          // In `kCommands` order.
};

}  // namespace lilivy::ui
