// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QWidget>

#include <cstddef>
#include <expected>
#include <string>
#include <vector>

#include "lilivy/core/command_line.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/viewport_grid.hpp"

class QEvent;
class QLineEdit;
class QPlainTextEdit;

namespace lilivy::ui {

/// The Command dock's content: a line to type commands into (object name
/// `command_input`) above a read-only log of what was typed and what came
/// of it (`command_log`).
///
/// Enter runs the line. Up and Down step through the lines entered before;
/// Tab completes a command's name, or lists the names it could become;
/// with nothing to complete, it moves the focus on as anywhere else. Esc
/// clears what is typed; on an empty line it is Edit > Select None. The
/// Edit menu's undo and redo keys act on the document, not on the line.
/// Every edit a command makes goes through the document's undo stack, like
/// any other. An error is logged under the line, with a caret at its
/// column.
///
/// The commands: `box <x> <y> <z>`, `undo`, `redo`, `layer new <name>`,
/// `layer current <name>`, `zoom extents`, `delete` (the selected objects,
/// as one undo step), `select all` and `select none`. A unique prefix of each word
/// will do (`z e`), and lengths are in millimetres, with an optional `mm`.
class CommandPanel final : public QWidget {
    Q_OBJECT

public:
    /// `document` and `viewports` must outlive the panel.
    CommandPanel(DocumentController& document, ViewportGrid& viewports);

protected:
    /// Takes Up, Down and Tab from the input line, and leaves the undo and
    /// redo keys to the Edit menu.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    using Handler = void (CommandPanel::*)(const core::ParsedCommand&);

    void add_command(const std::string& name, std::vector<core::ArgumentSpec> arguments,
                     Handler handler);

    void entered();
    void recall(bool older);
    /// Completes the typed command name; false if nothing could follow it.
    bool complete();

    void run_box(const core::ParsedCommand& command);
    void run_undo(const core::ParsedCommand& command);
    void run_redo(const core::ParsedCommand& command);
    void run_layer_new(const core::ParsedCommand& command);
    void run_layer_current(const core::ParsedCommand& command);
    void run_zoom_extents(const core::ParsedCommand& command);
    void run_delete(const core::ParsedCommand& command);
    void run_select_all(const core::ParsedCommand& command);
    void run_select_none(const core::ParsedCommand& command);
    void run_line(const core::ParsedCommand& command);
    void run_polyline(const core::ParsedCommand& command);
    void run_circle(const core::ParsedCommand& command);
    void run_arc(const core::ParsedCommand& command);
    void run_curve(const core::ParsedCommand& command);
    void run_rectangle(const core::ParsedCommand& command);
    void run_sphere(const core::ParsedCommand& command);
    void run_cylinder(const core::ParsedCommand& command);
    void run_cone(const core::ParsedCommand& command);
    void run_torus(const core::ParsedCommand& command);

    /// Adds `shape`, named `name`, to the current layer and logs `done`; or
    /// logs why the shape, or its addition, was refused.
    void add_shape(const std::string& name,
                   const std::expected<geometry::Shape, geometry::GeometryError>& shape,
                   const QString& done);

    /// Pushes `edit`, then logs `done` or the reason it was refused.
    void push(geometry::Edit edit, const QString& done);

    void report(const QString& text);
    /// Logs `message` under a caret at `column` of the line just echoed.
    void report_error(std::size_t column, const QString& message);

    DocumentController* document_;  // Not owned; outlive the panel.
    ViewportGrid* viewports_;
    core::CommandRegistry registry_;
    std::vector<Handler> handlers_;  // By handler id.
    // Children of the panel, which owns them.
    QLineEdit* input_;
    QPlainTextEdit* log_;
    std::vector<QString> history_;  // Lines entered, oldest first.
    std::size_t recalled_ = 0;      // The history entry shown; its size if none.
    QString draft_;                 // The line being typed, kept while recalling.
    QString rejection_;             // The last reason the document gave.
};

}  // namespace lilivy::ui
