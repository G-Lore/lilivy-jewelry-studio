// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/document_controller.hpp"

#include <QString>

#include <algorithm>
#include <optional>
#include <span>
#include <utility>
#include <variant>

#include "lilivy/core/layer.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/standard_layers.hpp"

namespace lilivy::ui {
namespace {

QString describe_one(core::LayerError error) {
    switch (error) {
        case core::LayerError::NoSuchLayer:
            return DocumentController::tr("That layer no longer exists.");
        case core::LayerError::EmptyName:
            return DocumentController::tr("A layer needs a name.");
        case core::LayerError::BadName:
            return DocumentController::tr(
                "That name cannot be used: it is too long, or holds a character that cannot be "
                "shown.");
        case core::LayerError::DuplicateName:
            return DocumentController::tr("Another layer already has that name.");
        case core::LayerError::IdTaken:
            return DocumentController::tr("That layer is already in the document.");
        case core::LayerError::UnknownId:
            return DocumentController::tr("That layer does not belong to this document.");
        case core::LayerError::LastLayer:
            return DocumentController::tr("The last layer cannot be removed.");
        case core::LayerError::CurrentLayer:
            return DocumentController::tr("The current layer cannot be removed.");
        case core::LayerError::InUse:
            return DocumentController::tr("A layer with objects on it cannot be removed.");
    }
    return {};
}

QString describe_one(geometry::ModelError error) {
    switch (error) {
        case geometry::ModelError::NoSuchObject:
            return DocumentController::tr("That object no longer exists.");
        case geometry::ModelError::LayerLocked:
            return DocumentController::tr("The layer is locked.");
        case geometry::ModelError::GemShape:
            return DocumentController::tr(
                "A gem keeps the shape of its cut and stays a gem: it can only be placed.");
    }
    return {};
}

}  // namespace

DocumentController::DocumentController() : document_{new_document()} {
    connect(&jobs_, &GeometryJobs::busy_changed, this, &DocumentController::busy_changed);
}

bool DocumentController::refuses_while_busy() {
    if (!jobs_.busy()) {
        return false;
    }
    Q_EMIT this->rejected(busy_refusal(jobs_.title()));
    return true;
}

bool DocumentController::push(geometry::Edit edit) {
    if (refuses_while_busy()) {
        return false;
    }
    if (auto pushed = document_.push(std::move(edit)); !pushed) {
        Q_EMIT this->rejected(describe(pushed.error()));
        return false;
    }
    document_changed();
    return true;
}

void DocumentController::undo() {
    if (refuses_while_busy()) {
        return;
    }
    if (document_.undo()) {
        document_changed();
    }
}

void DocumentController::redo() {
    if (refuses_while_busy()) {
        return;
    }
    const auto redone = document_.redo();
    if (!redone) {
        Q_EMIT this->rejected(describe(redone.error()));
    } else if (*redone) {
        document_changed();
    }
}

bool DocumentController::replace_document(geometry::Document document) {
    if (refuses_while_busy()) {
        return false;
    }
    document_ = std::move(document);
    // Empty before anyone hears of the new document: the ids held name
    // objects of the old one.
    const bool let_go = selection_.clear();
    Q_EMIT this->document_replaced();
    Q_EMIT this->changed();
    if (let_go) {
        Q_EMIT selection_changed();
    }
    return true;
}

void DocumentController::select(std::optional<geometry::ObjectId> picked, SelectMode mode) {
    if (picked && !can_select(*picked)) {
        picked.reset();
    }
    bool altered = false;
    switch (mode) {
        case SelectMode::Replace:
            if (!picked) {
                altered = selection_.clear();
            } else if (selection_.ids().size() != 1 || !selection_.contains(*picked)) {
                selection_.clear();
                altered = selection_.add(*picked);
            }
            break;
        case SelectMode::Add:
            altered = picked && selection_.add(*picked);
            break;
        case SelectMode::Remove:
            altered = picked && selection_.remove(*picked);
            break;
    }
    if (altered) {
        Q_EMIT selection_changed();
    }
}

void DocumentController::select_all() {
    bool altered = false;
    for (const geometry::Object& object : document_.model().objects()) {
        if (ui::selectable(object, document_.layers())) {
            altered = selection_.add(object.id) || altered;
        }
    }
    if (altered) {
        Q_EMIT selection_changed();
    }
}

void DocumentController::select_none() {
    if (selection_.clear()) {
        Q_EMIT selection_changed();
    }
}

void DocumentController::set_selection(std::span<const geometry::ObjectId> ids) {
    Selection wanted;
    for (const geometry::ObjectId id : ids) {
        if (can_select(id)) {
            wanted.add(id);
        }
    }
    if (!std::ranges::equal(wanted.ids(), selection_.ids())) {
        selection_ = std::move(wanted);
        Q_EMIT selection_changed();
    }
}

void DocumentController::document_changed() {
    const bool let_go = selection_.retain([this](geometry::ObjectId id) { return can_select(id); });
    Q_EMIT changed();
    if (let_go) {
        Q_EMIT selection_changed();
    }
}

bool DocumentController::can_select(geometry::ObjectId id) const noexcept {
    const auto object = document_.model().object(id);
    return object && ui::selectable(object->get(), document_.layers());
}

QString busy_refusal(const QString& title) {
    return DocumentController::tr("Busy: %1 — Esc cancels").arg(title);
}

QString describe(const geometry::EditError& error) {
    return std::visit([](auto kind) { return describe_one(kind); }, error);
}

}  // namespace lilivy::ui
