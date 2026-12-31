// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/gumball.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QKeyCombination>
#include <QKeyEvent>
#include <QObject>
#include <QString>

#include <cmath>
#include <optional>
#include <utility>

#include "lilivy/core/gumball.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/osnap.hpp"
#include "lilivy/ui/placement.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/viewport_grid.hpp"

namespace lilivy::ui {

Gumball::Gumball(DocumentController& document, ViewportGrid& viewports, CommandPanel& commands)
    : document_{&document}, viewports_{&viewports}, commands_{&commands} {
    // Anything that changes what the gumball would place ends a drag.
    const auto refresh = [this] {
        if (drag_) {
            cancel();
        }
        place();
    };
    // A drag of the old document's objects ends before anyone hears of the
    // new one.
    connect(document_, &DocumentController::document_replaced, this, &Gumball::cancel_drag);
    connect(document_, &DocumentController::changed, this, refresh);
    connect(document_, &DocumentController::selection_changed, this, refresh);
    connect(commands_, &CommandPanel::waiting_changed, this, refresh);
    // While a job runs the document is busy: the gumball is inert.
    connect(document_, &DocumentController::busy_changed, this, refresh);
    connect(viewports_, &ViewportGrid::gumball_pressed, this, &Gumball::pressed);
    connect(viewports_, &ViewportGrid::gumball_dragged, this, &Gumball::dragged);
    connect(viewports_, &ViewportGrid::gumball_released, this, &Gumball::released);
    place();
}

void Gumball::cancel_drag() {
    if (drag_) {
        cancel();
    }
}

void Gumball::set_enabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled && drag_) {
        cancel();
    }
    place();
}

void Gumball::stand_aside() {
    aside_ = true;
    cancel_drag();
    place();
}

void Gumball::stand_back() {
    aside_ = false;
    place();
}

void Gumball::place() {
    const auto ids = document_->selection().ids();
    centre_.reset();
    // While a command waits or a form is open, a click is theirs; while a
    // job runs, nothing moves.
    if (enabled_ && !aside_ && !ids.empty() && !commands_->waiting() && !document_->busy()) {
        if (const auto box = bounds_of(document_->document().model(), ids)) {
            centre_ = centre_of(*box);
        }
    }
    viewports_->set_gumball(centre_);
}

void Gumball::pressed(core::Handle handle, const PickRequest& request) {
    std::optional<core::GumballDrag> maths;
    if (centre_ && !commands_->waiting()) {
        maths = core::GumballDrag::start(handle, *centre_, request.ray);
    }
    if (!maths) {
        viewports_->end_gumball_drag();
        return;
    }
    const auto selected = document_->selection().ids();
    drag_ = Drag{.maths = *maths,
                 .ids = {selected.begin(), selected.end()},
                 .x = request.x,
                 .y = request.y,
                 .moved = false,
                 .placement = std::nullopt};
    // Esc is taken wherever the focus is, for as long as the drag lasts.
    QCoreApplication::instance()->installEventFilter(this);
}

void Gumball::dragged(const PickRequest& request) {
    if (!drag_ || !centre_) {
        return;
    }
    const float travelled = std::abs(request.x - drag_->x) + std::abs(request.y - drag_->y);
    const auto snap = snap_at(document_->document(), request, commands_->snap_kinds(), drag_->ids);
    // A point to snap to can be nearer than what Qt takes for a drag, and to
    // go onto one is to mean it: less is asked then, but more than the hand
    // shakes in a click.
    constexpr float kSnapDrag = 4.0F;
    if (travelled >= static_cast<float>(QApplication::startDragDistance()) ||
        (snap && travelled >= kSnapDrag)) {
        drag_->moved = true;
    }
    std::optional<core::Transform> placement;
    if (snap) {
        placement = drag_->maths.at(snap->point);
        viewports_->set_marker(request.view, snap->point, snap_kind_name(snap->kind));
    } else {
        placement = drag_->maths.at(request.ray);
        viewports_->clear_marker();
    }
    if (!placement) {
        return;  // The cursor gives no transform here: the last one stands.
    }
    drag_->placement = placement;
    viewports_->set_preview(drag_->ids, placement->to_matrix());
    viewports_->set_gumball(placement->apply(*centre_));
}

void Gumball::released(const PickRequest& request) {
    if (!drag_) {
        return;
    }
    dragged(request);  // Where the button came up counts.
    const Drag drag = std::move(*drag_);
    end_drag();
    if (!drag.moved || !drag.placement) {
        return;  // A click on a handle moves nothing.
    }
    auto edit = placement_edit(document_->document().model(), drag.ids, *drag.placement);
    if (!edit) {
        Q_EMIT this->refused(edit.error());
        return;
    }
    // A refusal is reported by the controller (`rejected`); either way the
    // gumball goes where the selection now is.
    document_->push(*std::move(edit));
    place();
}

void Gumball::cancel() {
    viewports_->end_gumball_drag();
    end_drag();
}

void Gumball::end_drag() {
    drag_.reset();
    QCoreApplication::instance()->removeEventFilter(this);
    viewports_->clear_preview();
    viewports_->clear_marker();
    viewports_->set_gumball(centre_);
}

bool Gumball::eventFilter(QObject* watched, QEvent* event) {
    if (drag_ && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        const auto* key = dynamic_cast<const QKeyEvent*>(event);
        if (key != nullptr && key->keyCombination() == QKeyCombination(Qt::Key_Escape)) {
            // Claimed first, so that Edit > Select None does not take it.
            event->accept();
            if (event->type() == QEvent::KeyPress) {
                cancel();
            }
            return true;
        }
    }
    return QObject::eventFilter(watched, event);
}

}  // namespace lilivy::ui
