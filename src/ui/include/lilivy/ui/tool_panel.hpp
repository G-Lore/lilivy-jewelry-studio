// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <cstddef>
#include <optional>
#include <string_view>
#include <vector>

#include "lilivy/ui/command_form.hpp"
#include "lilivy/ui/scrolling_panel.hpp"

class QCheckBox;
class QComboBox;
class QFormLayout;
class QKeyEvent;
class QLabel;
class QWidget;

namespace lilivy::ui {

class CommandActions;
class CommandPanel;
class DecimalSpinBox;

/// A page of the Properties dock (object name `tool_panel`): the form of the
/// command whose button was pressed, in the place of the properties while it
/// is open (ADR033).
///
/// Under the button's icon and label (`tool_heading`) it has a row for each
/// field of the form (`form_of`), named `tool_<field>` with spaces as
/// underscores: a list for a choice, a `DecimalSpinBox` for a number. A tick
/// box (`tool_<field>_on`) stands over the fields that may be left out, which
/// show while it is on. A list that hangs on a field before it (a ring's size
/// on its scale) is filled again when that one changes, with what says the
/// same.
///
/// **Create** (`tool_create`), or Enter in a field, composes the line a person
/// would type (`compose_line`) and runs it through the command line
/// (`CommandPanel::run`), so the log echoes it: the panel makes no edit of its
/// own. Once the command is done (`CommandPanel::settled`) the form closes,
/// and its values are kept for the next time, in `QSettings` under
/// `tool/<command>/<field>`, spaces as underscores. If it is refused the form
/// stays, with the reason under the buttons (`tool_message`). **Close**
/// (`tool_close`) closes it and runs nothing.
///
/// It shows and hides nothing but its own content: whoever holds it hears
/// `opened` and `closed`.
class ToolPanel final : public ScrollingPanel {
    Q_OBJECT

public:
    /// `commands` and `actions` must outlive the panel.
    ToolPanel(CommandPanel& commands, const CommandActions& actions);

    /// Opens the form of the command named `command`, which has one, with the
    /// values last used, and gives its first field the focus. One that is
    /// open already keeps what it holds.
    void open_form(std::string_view command);

    /// Closes the form that is open, if one is.
    void close_form();

    [[nodiscard]] bool is_open() const noexcept { return open_; }

Q_SIGNALS:
    void opened();
    void closed();

protected:
    /// Enter in a field is Create.
    void keyPressEvent(QKeyEvent* event) override;

private:
    /// A field and what shows it, children of the panel's content: a list or
    /// a number, and the tick box over it, if it has one.
    struct Row {
        const FormField* field;
        QComboBox* list;
        DecimalSpinBox* number;
        QCheckBox* tick;
    };

    /// Makes the content anew, for `form`.
    void build(const CommandForm& form);
    void add_row(QWidget& holder, QFormLayout& layout, const FormField& field);
    /// Fills the list of `row` with what the fields before it leave to choose
    /// from, and chooses `word`, or else what is nearest to what the field
    /// says in `before`, or else its first value.
    void fill(const Row& row, const QString& word, const FormValues& before);
    /// A choice was made in the list at `index`.
    void chosen(std::size_t index);
    /// What the fields hold, without those left out.
    [[nodiscard]] FormValues values() const;
    void create();
    /// What came of the line Create ran.
    void settled(const QString& text, bool done);
    /// Keeps `values` for the next time.
    void keep(const FormValues& values) const;

    CommandPanel* commands_;         // Not owned; outlives the panel.
    const CommandActions* actions_;  // The same.
    const CommandForm* form_ = nullptr;
    bool open_ = false;
    std::vector<Row> rows_;
    QLabel* message_ = nullptr;  // The content's.
    /// What the fields held when one that hangs on another was last chosen by
    /// hand: a scale changed and changed back gives the same size.
    FormValues meant_;
    /// The values of the line that Create ran, until it settles.
    std::optional<FormValues> sent_;
};

}  // namespace lilivy::ui
