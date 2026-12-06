// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QString>

#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"

namespace lilivy::ui {

/// The open document, for the widgets that show and edit it: every edit,
/// undo and redo goes through here, which tells them with `changed`.
///
/// A plain QObject, with no parent: create it before the widgets that hold
/// a reference to it, so that it outlives them.
class DocumentController final : public QObject {
    Q_OBJECT

public:
    [[nodiscard]] const geometry::Document& document() const noexcept { return document_; }

    /// Pushes `edit` onto the document's undo stack. Emits `changed` if it
    /// was applied, `rejected` with the reason if not; returns which.
    bool push(geometry::Edit edit);

    /// Undoes the last edit, if any, and emits `changed`.
    void undo();

    /// Redoes the last undone edit, if any, and emits `changed`; emits
    /// `rejected` if the document now refuses it.
    void redo();

Q_SIGNALS:
    /// The document's layers, objects or history changed.
    void changed();

    /// An edit was refused; `reason` is for a person to read.
    void rejected(const QString& reason);

private:
    geometry::Document document_;
};

/// Why an edit was refused, in words for the user.
[[nodiscard]] QString describe(const geometry::EditError& error);

}  // namespace lilivy::ui
