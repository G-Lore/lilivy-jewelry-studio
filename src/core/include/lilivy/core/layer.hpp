// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "lilivy/core/colour.hpp"

namespace lilivy::core {

/// Names a layer of a `LayerTable`. An id is never reused within a table,
/// so one kept after its layer was removed never names another layer.
class LayerId final {
public:
    constexpr explicit LayerId(std::uint32_t value) noexcept : value_{value} {}

    [[nodiscard]] constexpr std::uint32_t value() const noexcept { return value_; }

    friend constexpr auto operator<=>(const LayerId& lhs, const LayerId& rhs) noexcept = default;

private:
    std::uint32_t value_;
};

/// A layer: a named group of objects, drawn in its colour, that can be
/// hidden, and locked against changes to its objects.
struct Layer {
    LayerId id;
    std::string name;
    Rgb colour;
    bool visible;
    bool locked;
};

/// Why a layer edit was rejected.
enum class LayerError : std::uint8_t {
    NoSuchLayer,    ///< No layer has the id.
    EmptyName,      ///< A layer's name cannot be empty.
    BadName,        ///< No name: too long, or not text to show (`name_refusal`).
    DuplicateName,  ///< Another layer already has the name (compared exactly).
    IdTaken,        ///< A layer being restored has the id of one in the table.
    UnknownId,      ///< A layer being restored has an id this table never gave out.
    LastLayer,      ///< The table always keeps one layer.
    CurrentLayer,   ///< The current layer cannot be removed.
    InUse,          ///< A layer that holds objects cannot be removed.
};

/// The layers of a document, in display order, and which one is current:
/// the layer new objects go on.
///
/// The table is never empty and its current layer always exists: it starts
/// with layer 0, "Default", current, and refuses any edit that would break
/// either. Names are non-empty, unique, and such as a design file can hold
/// (`name_refusal`), so a document can always be saved. The table knows nothing of
/// objects: removal asks the caller whether a layer is in use.
class LayerTable final {
public:
    static constexpr LayerId kDefaultLayer{0};
    /// The Default layer's colour: yellow gold.
    static constexpr Rgb kDefaultColour{.red = 212, .green = 175, .blue = 55};

    LayerTable();

    [[nodiscard]] std::span<const Layer> layers() const noexcept { return layers_; }
    [[nodiscard]] LayerId current() const noexcept { return current_; }

    /// The layer `id` names, or `NoSuchLayer`. The reference lasts until the
    /// table next changes.
    [[nodiscard]] std::expected<std::reference_wrapper<const Layer>, LayerError> layer(
        LayerId id) const noexcept;

    /// The layer named exactly `name` (names are unique), or nothing if none
    /// is.
    [[nodiscard]] std::optional<LayerId> id_of(std::string_view name) const noexcept;

    /// The id the next successful `add` gives. Ids are handed out in
    /// increasing order and never twice, so the `n`th layer added from here
    /// on gets the `n`th id from this one: what lets an edit that adds layers
    /// and puts objects on them be built before it is applied.
    [[nodiscard]] LayerId next_id() const noexcept { return LayerId{next_id_}; }

    /// Where `id` is in display order, or nothing if no layer has it.
    [[nodiscard]] std::optional<std::size_t> position(LayerId id) const noexcept;

    /// Whether `id` names a layer that is visible; false if none does.
    [[nodiscard]] bool is_visible(LayerId id) const noexcept;

    /// Whether `id` names a layer that is locked; false if none does.
    [[nodiscard]] bool is_locked(LayerId id) const noexcept;

    /// Adds a visible, unlocked layer at the end, under a new id.
    [[nodiscard]] std::expected<LayerId, LayerError> add(std::string name, Rgb colour);

    /// Puts back `layer`, as it was, at `position` (the end if past it): how
    /// an undone removal, or a redone addition, returns a layer under its
    /// old id. Rejects an id the table never gave out (`add` mints them,
    /// so a later `add` cannot mint it again), and an id or a name the table
    /// already holds.
    [[nodiscard]] std::expected<void, LayerError> restore(Layer layer, std::size_t position);

    [[nodiscard]] std::expected<void, LayerError> rename(LayerId id, std::string name);

    /// Removes the layer `id` and returns it. Rejected, in this order: a
    /// layer that does not exist, the last layer, the current layer, and a
    /// layer for which `in_use(id)` is true.
    template <std::predicate<LayerId> InUse>
    [[nodiscard]] std::expected<Layer, LayerError> remove(LayerId id, const InUse& in_use) {
        if (const auto rejected = check_removable(id)) {
            return std::unexpected(*rejected);
        }
        if (std::invoke(in_use, id)) {
            return std::unexpected(LayerError::InUse);
        }
        return take(id);
    }

    [[nodiscard]] std::expected<void, LayerError> set_colour(LayerId id, Rgb colour);
    [[nodiscard]] std::expected<void, LayerError> set_visible(LayerId id, bool visible);
    [[nodiscard]] std::expected<void, LayerError> set_locked(LayerId id, bool locked);
    [[nodiscard]] std::expected<void, LayerError> set_current(LayerId id);

private:
    [[nodiscard]] Layer* find(LayerId id) noexcept;
    [[nodiscard]] std::optional<LayerError> check_name(const std::string& name,
                                                       std::optional<LayerId> renamed) const;
    [[nodiscard]] std::optional<LayerError> check_removable(LayerId id) const noexcept;
    [[nodiscard]] Layer take(LayerId id);

    std::vector<Layer> layers_;
    LayerId current_ = kDefaultLayer;
    std::uint32_t next_id_ = kDefaultLayer.value() + 1;
};

}  // namespace lilivy::core
