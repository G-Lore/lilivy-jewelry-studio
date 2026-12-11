// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <utility>

#include "lilivy/core/layer.hpp"
#include "lilivy/core/undo_stack.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"

namespace lilivy::geometry {

/// A design: its layers and objects, and the history of edits that made
/// them. Both are read-only from outside; every change is an `Edit` pushed
/// here, so every change can be undone.
class Document final {
public:
    [[nodiscard]] const core::LayerTable& layers() const noexcept { return state_.layers; }
    [[nodiscard]] const Model& model() const noexcept { return state_.model; }

    /// Applies `edit` and keeps it as the edit to undo next, clearing redo;
    /// a rejected edit changes nothing (`core::UndoStack::push`).
    std::expected<void, EditError> push(Edit edit) {
        return history_.push(state_, std::move(edit));
    }

    /// Reverts the last edit; returns whether there was one.
    bool undo() { return history_.undo(state_); }

    /// Applies the last undone edit again; returns whether there was one.
    std::expected<bool, EditError> redo() { return history_.redo(state_); }

    [[nodiscard]] bool can_undo() const noexcept { return history_.can_undo(); }
    [[nodiscard]] bool can_redo() const noexcept { return history_.can_redo(); }

    /// Marks the design as it is now as saved (`core::UndoStack::mark_clean`).
    void mark_clean() noexcept { history_.mark_clean(); }

    /// Whether the design is as it was when last marked saved: false if it
    /// never was, or if an edit since cannot be undone back to it.
    [[nodiscard]] bool is_clean() const noexcept { return history_.is_clean(); }

    /// Forgets every edit, to undo and to redo, and the saved mark: the
    /// design as it is now is where its history starts. How a document read
    /// from a file starts with no edit to undo.
    void clear_history() noexcept { history_.clear(); }

private:
    DocumentState state_;
    core::UndoStack<Edit, DocumentState, EditError> history_;
};

}  // namespace lilivy::geometry
