// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/command_form.hpp"
#include "lilivy/ui/form_slots.hpp"
#include "lilivy/ui/scrolling_panel.hpp"
#include "lilivy/ui/selection.hpp"

class QCheckBox;
class QComboBox;
class QFormLayout;
class QKeyEvent;
class QLabel;
class QPushButton;
class QWidget;

namespace lilivy::ui {

class CommandActions;
class CommandPanel;
class DecimalSpinBox;
class DocumentController;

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
/// same. A stone's size is its diameter, or for a cut that takes two numbers
/// its length and under it its width (`tool_<field>_width`), which follows
/// the length in the ratio it had, at first the cut's standard one, within
/// what `core` makes.
///
/// Over the fields is a row for each slot (`FormSlot`), named `tool_slot_<n>`
/// from 0: the name of what is picked for it, or how many are, or what to
/// click. The slots are read from the selection, and while a form that has
/// any is open the selection is what fills them and nothing else, in their
/// order, which is the order the command takes. A click in a view is offered
/// to the form (`take_pick`).
///
/// **Create** (`tool_create`), or Enter in a field, waits until no slot is
/// empty. It composes the line a person would type (`compose_line`) and runs
/// it through the command line (`CommandPanel::run`), so the log echoes it:
/// the panel makes no edit of its own. Once the command is done
/// (`CommandPanel::settled`) the form closes, and its values are kept for the
/// next time, in `QSettings` under `tool/<command>/<field>`, spaces as
/// underscores. If it is refused the form stays, with the reason under the
/// buttons (`tool_message`). **Close** (`tool_close`) closes it and runs
/// nothing.
///
/// A command that starts a job is done when the job lands: until then the
/// fields are closed and **Stop** (`tool_end`), which cancels the job, is in
/// the place of Create. The form closed meanwhile, the job goes on.
///
/// For a command that waits for points on surfaces Create reads **Place**: the
/// fields close, each click in a view on a surface places one, and the panel
/// says how many, or why a click placed none (`CommandPanel::surface_answered`).
/// **Done** (`tool_end`), or Enter, ends it, and so does closing the form.
/// What was placed stays; the form closes if anything was.
///
/// It shows and hides nothing but its own content: whoever holds it hears
/// `opened` and `closed`.
class ToolPanel final : public ScrollingPanel {
    Q_OBJECT

public:
    /// `commands`, `actions` and `document` must outlive the panel.
    ToolPanel(CommandPanel& commands, const CommandActions& actions, DocumentController& document);

    /// Opens the form of the command named `command`, which has one, with the
    /// values last used, and gives its first field the focus. What is
    /// selected fills its slots, in the order picked; what suits none is let
    /// go. One that is open already keeps what it holds.
    void open_form(std::string_view command);

    /// Closes the form that is open, if one is.
    void close_form();

    [[nodiscard]] bool is_open() const noexcept { return open_; }

    /// Offers the form a click in a view that picked `picked`, in `mode`.
    /// Returns whether it was the form's: false with no form open, or one
    /// without slots, or a click that removes, which are the selection's.
    ///
    /// A plain click adds, as one that adds does: the object goes into the
    /// first slot it suits that has room, or, if those it suits are full, takes
    /// the place of what the last of them holds. One of the wrong kind, or
    /// picked already, is left where it is and the panel says so, and a click
    /// on nothing changes nothing. Nor does any click while the form's job
    /// runs.
    bool take_pick(std::optional<geometry::ObjectId> picked, SelectMode mode);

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
        /// Of a `GemSize`: its width, and what its first number is called.
        DecimalSpinBox* width;
        QLabel* label;
    };

    /// What the form is at.
    enum class Stage : std::uint8_t {
        Asking,   ///< Its fields are open.
        Running,  ///< The line is being run, and has not returned.
        Working,  ///< The line started a job, which goes on.
        Placing,  ///< The line's command waits for points on surfaces.
    };

    /// Makes the content anew, for `form`.
    void build(const CommandForm& form);
    void add_slot(const FormSlot& slot);
    void add_row(const FormField& field);
    void add_buttons(QWidget& content);
    /// Shows each row, unless a tick box over it, or over those before it, is
    /// off.
    void show_rows();
    /// The list or the number that shows `row`.
    [[nodiscard]] static QWidget* field_of(const Row& row);
    /// What the selection puts in each slot.
    [[nodiscard]] FilledSlots filled() const;
    /// Makes the selection what fills the slots, and shows it.
    void fit_selection();
    /// Shows `text` under the buttons, or nothing there if it is empty.
    void say(const QString& text);
    /// Goes to `stage`, and shows the buttons it has.
    void enter(Stage stage);
    /// Makes the two numbers of the `GemSize` `row`, holding `kept`, or its
    /// first value if that is no size.
    void add_size(Row& row, const QString& kept);
    /// Has the numbers of the `GemSize` `row` be those its cut takes, its
    /// width the length over `ratio_`.
    void fit_size(const Row& row);
    /// Fills the list of `row` with what the fields before it leave to choose
    /// from, and chooses `word`, or else what is nearest to what the field
    /// says in `before`, or else its first value.
    void fill(const Row& row, const QString& word, const FormValues& before);
    /// A choice was made in the list at `index`.
    void chosen(std::size_t index);
    /// What the fields hold, without those left out.
    [[nodiscard]] FormValues values() const;
    void create();
    /// Stop, or Done: ends the job, or the wait for points.
    void end();
    /// A point was given to the command that waits for them.
    void answered(const QString& text, std::size_t placed);
    /// What came of a line, which may be the one Create ran.
    void settled(const QString& text, bool done);
    /// Keeps `values` for the next time.
    void keep(const FormValues& values) const;

    CommandPanel* commands_;         // Not owned; outlives the panel.
    const CommandActions* actions_;  // The same.
    DocumentController* document_;   // The same.
    const CommandForm* form_ = nullptr;
    bool open_ = false;
    Stage stage_ = Stage::Asking;
    // The content's: the slots and the fields in one widget, and the rest.
    QWidget* asked_ = nullptr;
    QFormLayout* layout_ = nullptr;
    std::vector<QLabel*> slots_;
    std::vector<Row> rows_;
    QPushButton* create_ = nullptr;
    QPushButton* end_ = nullptr;
    QLabel* message_ = nullptr;
    std::size_t placed_ = 0;  // By the wait for points that goes on.
    /// The length of a stone over its width, as last typed or as its cut has
    /// it.
    double ratio_ = 1.0;
    /// What the fields held when one that hangs on another was last chosen by
    /// hand: a scale changed and changed back gives the same size.
    FormValues meant_;
    /// The values of the line that Create ran, until it settles.
    std::optional<FormValues> sent_;
};

}  // namespace lilivy::ui
