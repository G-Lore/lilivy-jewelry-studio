// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QString>

#include <optional>
#include <span>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/selection.hpp"

namespace lilivy::ui {

/// How closely the triangles and edges of every object the application adds
/// to the document follow its shape, and of what it writes to an STL file.
inline constexpr core::Millimetres kDisplayDeflection{0.01};

/// The open document, for the widgets that show and edit it: every edit,
/// undo and redo goes through here, which tells them with `changed`.
///
/// It also holds the selection, which is not part of the document and is
/// not undone: it changes only through the calls below, which emit
/// `selection_changed` when it does. It holds only selectable objects
/// (`ui::selectable`): after every change to the document, an object that
/// has left the model, or whose layer is now hidden or locked, is let go,
/// before `changed` is emitted.
///
/// It owns the one worker that runs long geometry (`jobs`, ADR024). While a
/// job runs, the document is *busy*: `push`, `undo`, `redo` and
/// `replace_document` refuse, emitting `rejected` with the job's title, so
/// that nothing changes the document the job's landing will edit. The
/// commands refuse first, at dispatch; this is the backstop. The selection
/// stays live.
///
/// A plain QObject, with no parent: create it before the widgets that hold
/// a reference to it, so that it outlives them.
class DocumentController final : public QObject {
    Q_OBJECT

public:
    /// Holds an empty document, marked saved (`mark_clean`): it has nothing
    /// in it to lose, so nothing asks to save it until it is edited.
    DocumentController();

    [[nodiscard]] const geometry::Document& document() const noexcept { return document_; }
    [[nodiscard]] const Selection& selection() const noexcept { return selection_; }

    /// The worker that runs long geometry for this document.
    [[nodiscard]] GeometryJobs& jobs() noexcept { return jobs_; }

    /// Whether a job runs, and the document refuses every change.
    [[nodiscard]] bool busy() const noexcept { return jobs_.busy(); }

    /// Changes the selection as a click that picked `picked` does in `mode`
    /// (`SelectMode`). An object that is not selectable is not selected.
    void select(std::optional<geometry::ObjectId> picked, SelectMode mode);

    /// Adds every selectable object to the selection, in the model's order,
    /// after those already selected.
    void select_all();

    /// Empties the selection.
    void select_none();

    /// Makes the selection `ids`, in their order, less any that is not
    /// selectable: to put back a selection a click changed by mistake.
    void set_selection(std::span<const geometry::ObjectId> ids);

    /// Pushes `edit` onto the document's undo stack. Emits `changed` if it
    /// was applied, `rejected` with the reason if not (busy, too); returns
    /// which.
    bool push(geometry::Edit edit);

    /// Undoes the last edit, if any, and emits `changed`; emits `rejected`
    /// while busy.
    void undo();

    /// Redoes the last undone edit, if any, and emits `changed`; emits
    /// `rejected` if the document now refuses it, or while busy.
    void redo();

    /// Whether a job runs; if so, emits `rejected`, naming it. What is about
    /// to ask in a dialog how to change or write the document asks this first:
    /// a job can land under the dialog, and the answer would then be for a
    /// document that is no longer open.
    bool refuses_while_busy();

    /// Makes `document` the open document, in place of the one held (File >
    /// New and Open): empties the selection, emits `document_replaced`, then
    /// `changed`, then `selection_changed` if anything was selected. Refused
    /// while busy (`rejected`), keeping the document held; returns which.
    [[nodiscard]] bool replace_document(geometry::Document document);

    /// Marks the document's present state as the one saved
    /// (`geometry::Document::mark_clean`), after a save. Emits nothing:
    /// neither the document's content nor its history changes.
    void mark_clean() noexcept { document_.mark_clean(); }

Q_SIGNALS:
    /// Another document took the place of the one held
    /// (`replace_document`), before `changed` says so. Ids and revisions
    /// start again at 0 in every model, so one (id, revision) now may name
    /// other geometry than before: whoever keeps anything under them drops
    /// it here (the views, Properties), and whoever is part-way through an
    /// operation on the old document's objects ends it (a command that
    /// waits, a gumball drag).
    void document_replaced();

    /// The document's layers, objects or history changed.
    void changed();

    /// An edit was refused; `reason` is for a person to read.
    void rejected(const QString& reason);

    /// The selection changed.
    void selection_changed();

    /// A job started (`true`) or ended (`false`): `busy` changed.
    void busy_changed(bool busy);

private:
    /// After a change to the document: lets go of what can no longer be
    /// selected, emits `changed`, then `selection_changed` if it let go.
    void document_changed();
    [[nodiscard]] bool can_select(geometry::ObjectId id) const noexcept;

    geometry::Document document_;
    Selection selection_;
    // Last: destroyed first, stopping and joining a job that runs.
    GeometryJobs jobs_;
};

/// Why the document refuses a change while the job `title` runs, for the
/// user.
[[nodiscard]] QString busy_refusal(const QString& title);

/// Why an edit was refused, in words for the user.
[[nodiscard]] QString describe(const geometry::EditError& error);

}  // namespace lilivy::ui
