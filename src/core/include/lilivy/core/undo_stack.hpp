// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <concepts>
#include <cstddef>
#include <expected>
#include <optional>
#include <utility>
#include <vector>

namespace lilivy::core {

/// An edit record of a `Target`: `apply` makes the edit, or rejects it with
/// an `Error` and leaves the target as it was; `revert` takes back the edit
/// that the last `apply` made. A record may keep, in `apply`, what `revert`
/// needs, and `apply` may run again after `revert` (a redo): it must then
/// make the same edit, under the same ids.
template <typename Record, typename Target, typename Error>
concept UndoableEdit = std::movable<Record> && requires(Record& record, Target& target) {
    { record.apply(target) } -> std::same_as<std::expected<void, Error>>;
    { record.revert(target) } -> std::same_as<void>;
};

/// The undo and redo history of a `Target`, as edit records.
///
/// The stack is generic so that `core` knows no record: the records of a
/// document hold shapes, which only the geometry layer may see. They are
/// values, kept in the stack; the target is passed to every call, so no
/// record holds a reference that could outlive it. Pass the same target
/// every time: the history is only valid for the target it was made on.
///
/// History is unbounded.
///
/// The stack can mark a point of its history as clean (`mark_clean`): the
/// state a target was in when it was last saved. Undo and redo move away
/// from that point and back to it; a push made where the mark cannot be
/// reached again, below it, makes the history clean nowhere.
template <typename Record, typename Target, typename Error>
    requires UndoableEdit<Record, Target, Error>
class UndoStack final {
public:
    /// Applies `record` to `target` and, if it was applied, keeps it as the
    /// edit to undo next, and forgets every edit that could be redone. A
    /// rejected record leaves the stack as it was and returns its error.
    std::expected<void, Error> push(Target& target, Record record) {
        auto applied = record.apply(target);
        if (!applied) {
            return applied;
        }
        // Below the mark, the edits that led up to it are the ones being
        // forgotten: no undo or redo reaches the clean state again.
        if (clean_ && done_.size() < *clean_) {
            clean_.reset();
        }
        undone_.clear();
        done_.push_back(std::move(record));
        return {};
    }

    /// Reverts the last edit applied, if any; returns whether there was one.
    bool undo(Target& target) {
        if (done_.empty()) {
            return false;
        }
        done_.back().revert(target);
        undone_.push_back(std::move(done_.back()));
        done_.pop_back();
        return true;
    }

    /// Applies again the last edit undone, if any; returns whether there was
    /// one. An edit that is now rejected stays to be redone, and the error is
    /// returned.
    std::expected<bool, Error> redo(Target& target) {
        if (undone_.empty()) {
            return false;
        }
        if (auto applied = undone_.back().apply(target); !applied) {
            return std::unexpected(std::move(applied).error());
        }
        done_.push_back(std::move(undone_.back()));
        undone_.pop_back();
        return true;
    }

    [[nodiscard]] bool can_undo() const noexcept { return !done_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !undone_.empty(); }

    /// Marks the present point of the history as clean: what the target is
    /// now is what was saved.
    void mark_clean() noexcept { clean_ = done_.size(); }

    /// Whether the history is at the point last marked clean. False if none
    /// was marked, or the mark can no longer be reached (`push`).
    [[nodiscard]] bool is_clean() const noexcept { return clean_ == done_.size(); }

    /// Forgets every edit, to undo and to redo, and the clean mark: the
    /// target as it is now is where the history starts.
    void clear() noexcept {
        done_.clear();
        undone_.clear();
        clean_.reset();
    }

private:
    std::vector<Record> done_;    // Oldest first: back() is undone next.
    std::vector<Record> undone_;  // Most recently undone last: back() is redone next.
    // The size of done_ when the history was marked clean; nothing if it
    // never was, or if that point can no longer be reached.
    std::optional<std::size_t> clean_;
};

}  // namespace lilivy::core
