// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/model.hpp"

#include <algorithm>
#include <expected>
#include <functional>
#include <vector>

#include "lilivy/core/layer.hpp"

namespace lilivy::geometry {

std::expected<std::reference_wrapper<const Object>, ModelError> Model::object(
    ObjectId id) const noexcept {
    const auto found = std::ranges::find(objects_, id, &Object::id);
    if (found == objects_.end()) {
        return std::unexpected(ModelError::NoSuchObject);
    }
    return std::cref(*found);
}

bool Model::uses(core::LayerId layer) const noexcept {
    return std::ranges::contains(objects_, layer, &Object::layer);
}

std::vector<DisplayItem> Model::visible_items(const core::LayerTable& layers) const {
    std::vector<DisplayItem> items;
    for (const Object& entry : objects_) {
        const auto layer = layers.layer(entry.layer);
        if (layer && layer->get().visible) {
            items.push_back(DisplayItem{.id = entry.id,
                                        .revision = entry.revision,
                                        .mesh = std::cref(entry.mesh),
                                        .edges = std::cref(entry.edges),
                                        .colour = layer->get().colour});
        }
    }
    return items;
}

}  // namespace lilivy::geometry
