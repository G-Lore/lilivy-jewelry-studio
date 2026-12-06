// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/document_controller.hpp"

#include <QString>

#include <utility>
#include <variant>

#include "lilivy/core/layer.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"

namespace lilivy::ui {
namespace {

QString describe_one(core::LayerError error) {
    switch (error) {
        case core::LayerError::NoSuchLayer:
            return DocumentController::tr("That layer no longer exists.");
        case core::LayerError::EmptyName:
            return DocumentController::tr("A layer needs a name.");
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
    }
    return {};
}

}  // namespace

bool DocumentController::push(geometry::Edit edit) {
    if (auto pushed = document_.push(std::move(edit)); !pushed) {
        Q_EMIT this->rejected(describe(pushed.error()));
        return false;
    }
    Q_EMIT changed();
    return true;
}

void DocumentController::undo() {
    if (document_.undo()) {
        Q_EMIT changed();
    }
}

void DocumentController::redo() {
    const auto redone = document_.redo();
    if (!redone) {
        Q_EMIT this->rejected(describe(redone.error()));
    } else if (*redone) {
        Q_EMIT changed();
    }
}

QString describe(const geometry::EditError& error) {
    return std::visit([](auto kind) { return describe_one(kind); }, error);
}

}  // namespace lilivy::ui
