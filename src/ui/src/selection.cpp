// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/selection.hpp"

#include <Qt>

#include <optional>
#include <vector>

#include "lilivy/core/layer.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/model.hpp"

namespace lilivy::ui {

bool Selection::add(geometry::ObjectId id) {
    if (!members_.insert(id).second) {
        return false;
    }
    ids_.push_back(id);
    return true;
}

bool Selection::remove(geometry::ObjectId id) {
    if (members_.erase(id) == 0) {
        return false;
    }
    std::erase(ids_, id);
    return true;
}

bool Selection::clear() noexcept {
    if (ids_.empty()) {
        return false;
    }
    ids_.clear();
    members_.clear();
    return true;
}

bool Selection::contains(geometry::ObjectId id) const noexcept { return members_.contains(id); }

SelectMode select_mode(Qt::KeyboardModifiers modifiers) noexcept {
    if (modifiers.testFlag(Qt::ControlModifier)) {
        return SelectMode::Remove;
    }
    if (modifiers.testFlag(Qt::ShiftModifier)) {
        return SelectMode::Add;
    }
    return SelectMode::Replace;
}

bool selectable(const geometry::Object& object, const core::LayerTable& layers) noexcept {
    return layers.is_visible(object.layer) && !layers.is_locked(object.layer);
}

std::optional<geometry::ObjectId> pick(const geometry::Model& model, const core::LayerTable& layers,
                                       const PickRequest& request, float tolerance) noexcept {
    struct Nearest {
        geometry::ObjectId id;
        float distance;
        bool selectable;
    };
    std::optional<Nearest> face;
    std::optional<Nearest> edge;
    for (const geometry::Object& object : model.objects()) {
        // A locked object is drawn, so its faces hide what is behind them
        // even though it cannot be picked itself.
        if (!layers.is_visible(object.layer)) {
            continue;
        }
        const bool can_pick = selectable(object, layers);
        if (const auto hit = core::pick_mesh(request.ray, object.mesh)) {
            if (!face || *hit < face->distance) {
                face = Nearest{.id = object.id, .distance = *hit, .selectable = can_pick};
            }
        }
        // Edges matter only while no face is hit.
        if (face || !can_pick) {
            continue;
        }
        for (const core::Polyline& line : object.edges.edges) {
            const float distance = core::screen_distance(
                line, request.view_projection, request.width, request.height, request.x, request.y);
            if (distance <= tolerance && (!edge || distance < edge->distance)) {
                edge = Nearest{.id = object.id, .distance = distance, .selectable = true};
            }
        }
    }
    if (face) {
        if (!face->selectable) {
            return std::nullopt;
        }
        return face->id;
    }
    if (edge) {
        return edge->id;
    }
    return std::nullopt;
}

}  // namespace lilivy::ui
