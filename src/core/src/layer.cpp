// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/layer.hpp"

#include <algorithm>
#include <cstddef>
#include <expected>
#include <functional>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/name.hpp"

namespace lilivy::core {

LayerTable::LayerTable()
    : layers_{Layer{.id = kDefaultLayer,
                    .name = "Default",
                    .colour = kDefaultColour,
                    .visible = true,
                    .locked = false}} {}

std::expected<std::reference_wrapper<const Layer>, LayerError> LayerTable::layer(
    LayerId id) const noexcept {
    const auto found = std::ranges::find(layers_, id, &Layer::id);
    if (found == layers_.end()) {
        return std::unexpected(LayerError::NoSuchLayer);
    }
    return std::cref(*found);
}

std::optional<LayerId> LayerTable::id_of(std::string_view name) const noexcept {
    const auto found = std::ranges::find(layers_, name, &Layer::name);
    if (found == layers_.end()) {
        return std::nullopt;
    }
    return found->id;
}

std::optional<std::size_t> LayerTable::position(LayerId id) const noexcept {
    const auto found = std::ranges::find(layers_, id, &Layer::id);
    if (found == layers_.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(std::distance(layers_.begin(), found));
}

bool LayerTable::is_visible(LayerId id) const noexcept {
    const auto found = layer(id);
    return found && found->get().visible;
}

bool LayerTable::is_locked(LayerId id) const noexcept {
    const auto found = layer(id);
    return found && found->get().locked;
}

std::expected<LayerId, LayerError> LayerTable::add(std::string name, Rgb colour) {
    if (const auto rejected = check_name(name, std::nullopt)) {
        return std::unexpected(*rejected);
    }
    const LayerId id{next_id_};
    layers_.push_back(Layer{
        .id = id, .name = std::move(name), .colour = colour, .visible = true, .locked = false});
    ++next_id_;
    return id;
}

std::expected<void, LayerError> LayerTable::restore(Layer layer, std::size_t position) {
    if (layer.id.value() >= next_id_) {
        return std::unexpected(LayerError::UnknownId);
    }
    if (find(layer.id) != nullptr) {
        return std::unexpected(LayerError::IdTaken);
    }
    if (const auto rejected = check_name(layer.name, std::nullopt)) {
        return std::unexpected(*rejected);
    }
    const auto at = std::min(position, layers_.size());
    layers_.insert(layers_.begin() + static_cast<std::ptrdiff_t>(at), std::move(layer));
    return {};
}

std::expected<void, LayerError> LayerTable::rename(LayerId id, std::string name) {
    Layer* const target = find(id);
    if (target == nullptr) {
        return std::unexpected(LayerError::NoSuchLayer);
    }
    if (const auto rejected = check_name(name, id)) {
        return std::unexpected(*rejected);
    }
    target->name = std::move(name);
    return {};
}

std::expected<void, LayerError> LayerTable::set_colour(LayerId id, Rgb colour) {
    Layer* const target = find(id);
    if (target == nullptr) {
        return std::unexpected(LayerError::NoSuchLayer);
    }
    target->colour = colour;
    return {};
}

std::expected<void, LayerError> LayerTable::set_visible(LayerId id, bool visible) {
    Layer* const target = find(id);
    if (target == nullptr) {
        return std::unexpected(LayerError::NoSuchLayer);
    }
    target->visible = visible;
    return {};
}

std::expected<void, LayerError> LayerTable::set_locked(LayerId id, bool locked) {
    Layer* const target = find(id);
    if (target == nullptr) {
        return std::unexpected(LayerError::NoSuchLayer);
    }
    target->locked = locked;
    return {};
}

std::expected<void, LayerError> LayerTable::set_current(LayerId id) {
    if (find(id) == nullptr) {
        return std::unexpected(LayerError::NoSuchLayer);
    }
    current_ = id;
    return {};
}

Layer* LayerTable::find(LayerId id) noexcept {
    const auto found = std::ranges::find(layers_, id, &Layer::id);
    return found == layers_.end() ? nullptr : &*found;
}

std::optional<LayerError> LayerTable::check_name(const std::string& name,
                                                 std::optional<LayerId> renamed) const {
    if (name.empty()) {
        return LayerError::EmptyName;
    }
    if (name_refusal(name)) {
        return LayerError::BadName;
    }
    const bool taken = std::ranges::any_of(
        layers_, [&](const Layer& other) { return other.name == name && other.id != renamed; });
    if (taken) {
        return LayerError::DuplicateName;
    }
    return std::nullopt;
}

std::optional<LayerError> LayerTable::check_removable(LayerId id) const noexcept {
    if (!position(id)) {
        return LayerError::NoSuchLayer;
    }
    if (layers_.size() == 1) {
        return LayerError::LastLayer;
    }
    if (id == current_) {
        return LayerError::CurrentLayer;
    }
    return std::nullopt;
}

Layer LayerTable::take(LayerId id) {
    const auto found = std::ranges::find(layers_, id, &Layer::id);
    Layer removed = std::move(*found);
    layers_.erase(found);
    return removed;
}

}  // namespace lilivy::core
