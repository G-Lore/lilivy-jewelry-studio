// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QWidget>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "lilivy/core/command_line.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/fillet.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/selection.hpp"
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
///
/// The sweeps take the selected curves, in the order they were picked, and
/// keep them: `extrude <vector>` and `revolve <axis point> <axis>
/// <degrees>` each selected curve, `sweep one` takes a rail and then its
/// profiles, `sweep two` two rails and then one profile, and `loft` its
/// sections in order. A result is a solid where its profiles or sections
/// are closed curves that lie flat, and a surface otherwise; the profile of
/// `sweep two` must be closed and flat, so it always makes a solid. Results
/// go on the current layer, several as one undo step, and a refusal among
/// several names the curve by its place in the selection. Too few objects
/// selected, or too many, is logged as what the command wanted.
///
/// `fillet <radius>` and `chamfer <distance>` take one selected solid, a
/// size from the modeling tolerance to the modeling extent, and then wait
/// for its edges: the panel says so, and a click in any view picks the
/// edge of that solid nearest the click, within `kPickTolerance` pixels,
/// that no face hides (of two the same distance away, the nearer the
/// eye), or lets it go if it was picked. The picked edges are drawn over
/// the scene (`ViewportGrid::set_overlay`). Enter on an empty line rounds
/// or bevels them, in place, as one undo step (`Edit::replace_shape`: the
/// solid keeps its id, name and layer); if the geometry refuses them, the
/// command says why and keeps waiting, its picks kept. Esc
/// cancels, and so does any change to the document or the selection,
/// which leave the document as it was. While a command waits, a typed
/// line runs nothing, and the main window hands every click in a view to
/// the panel (`take_click`) rather than to the selection.
class CommandPanel final : public QWidget {
    Q_OBJECT

public:
    /// `document` and `viewports` must outlive the panel.
    CommandPanel(DocumentController& document, ViewportGrid& viewports);

    /// Whether a command waits for picks in the views.
    [[nodiscard]] bool waiting() const noexcept { return prompt_.has_value(); }

    /// Hands a click in a view to the command that waits, if one does:
    /// returns whether it took the click.
    bool take_click(const PickRequest& request);

    /// The last click taken was the first of a double-click: takes back
    /// what it did. Returns whether a command waits, and so took it.
    bool withdraw_click();

    /// The edges picked so far, in the order they were first picked.
    [[nodiscard]] std::span<const geometry::EdgeId> picked_edges() const noexcept;

protected:
    /// Takes Up, Down and Tab from the input line, and leaves the undo and
    /// redo keys to the Edit menu.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    using Handler = void (CommandPanel::*)(const core::ParsedCommand&);

    /// What a command that waits for edges does with them.
    enum class EdgeOperation : std::uint8_t { Fillet, Chamfer };

    /// A command waiting for edges of one solid: `size` is the radius or
    /// the distance.
    struct EdgePrompt {
        EdgeOperation operation;
        core::Millimetres size;
        geometry::ObjectId object;
        std::vector<geometry::EdgeId> picked;
        /// `picked` before the last click, which a double-click puts back.
        std::vector<geometry::EdgeId> before_click;
    };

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
    void run_extrude(const core::ParsedCommand& command);
    void run_revolve(const core::ParsedCommand& command);
    void run_sweep_one(const core::ParsedCommand& command);
    void run_sweep_two(const core::ParsedCommand& command);
    void run_loft(const core::ParsedCommand& command);
    void run_union(const core::ParsedCommand& command);
    void run_difference(const core::ParsedCommand& command);
    void run_intersection(const core::ParsedCommand& command);
    void run_fillet(const core::ParsedCommand& command);
    void run_chamfer(const core::ParsedCommand& command);

    /// Starts waiting for edges of the one selected solid, the size (the
    /// command's first argument) checked first, or logs what is wrong.
    void start_edge_prompt(EdgeOperation operation, const core::ParsedCommand& command);
    /// Runs the operation on the picked edges and ends the wait; if the
    /// geometry refuses them, logs why and keeps waiting.
    void finish_edge_prompt();
    /// Ends the wait, changing nothing, and logs `why`.
    void cancel_edge_prompt(const QString& why);
    /// Ends the wait: no command waits, and no edge is drawn picked.
    void end_edge_prompt();
    /// Draws the picked edges over the scene.
    void show_picked();

    /// The selected object `id`, which the model holds: the selection holds
    /// only objects of the model.
    [[nodiscard]] const geometry::Object& selected_object(geometry::ObjectId id) const;

    /// The shapes of the selected objects, in pick order, if from `least`
    /// to `most` are selected; else logs `wanted` with the count selected,
    /// and returns none.
    [[nodiscard]] std::optional<std::vector<geometry::Shape>> selected_shapes(
        std::size_t least, std::size_t most, const QString& wanted);

    /// Adds `shape`, named `name`, to the current layer and logs `done`; or
    /// logs why the shape, or its addition, was refused.
    void add_shape(const std::string& name,
                   const std::expected<geometry::Shape, geometry::GeometryError>& shape,
                   const QString& done);

    /// Adds every one of `shapes`, each named `name`, to the current layer
    /// as one undo step, and logs `done`; or, if any was refused, adds none
    /// and logs why.
    void add_shapes(const std::string& name,
                    std::span<const std::expected<geometry::Shape, geometry::GeometryError>> shapes,
                    const QString& done);

    /// Replaces the selected objects with `shape`, made from them, as one
    /// undo step: each of them removed, and `shape` added, named as the
    /// first of them is and on its layer. Logs `done`, or why the shape,
    /// or the edit, was refused, which changes nothing.
    void replace_selection(const std::expected<geometry::Shape, geometry::GeometryError>& shape,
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
    std::vector<QString> history_;      // Lines entered, oldest first.
    std::size_t recalled_ = 0;          // The history entry shown; its size if none.
    QString draft_;                     // The line being typed, kept while recalling.
    QString rejection_;                 // The last reason the document gave.
    std::optional<EdgePrompt> prompt_;  // The command that waits, if one does.
};

}  // namespace lilivy::ui
