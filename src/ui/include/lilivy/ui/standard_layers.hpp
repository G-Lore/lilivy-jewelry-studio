// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "lilivy/core/layer.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"

namespace lilivy::ui {

/// The layers Lilivy makes by itself: the one a new design starts with, and
/// those that gems, cutters and settings go on (`layer_colours.hpp`). Each is
/// made with its name in the language in use, which is the design's from
/// then on, and is found again under its name in any language, so a design
/// made in one goes on in another (ADR031).
enum class StandardLayer : std::uint8_t {
    Default,
    Gems,
    Cutters,
    Settings,
};

/// Every one of them.
inline constexpr std::array kStandardLayers{StandardLayer::Default, StandardLayer::Gems,
                                            StandardLayer::Cutters, StandardLayer::Settings};

/// The name `layer` is made with, in the language in use.
[[nodiscard]] std::string standard_layer_name(StandardLayer layer);

/// The layer that `name` is the name of in some language the program has.
[[nodiscard]] std::optional<StandardLayer> standard_layer_named(std::string_view name);

/// The layer of `layers` that is `layer`, by its name in the language in use
/// or else in any other; nothing if there is none.
[[nodiscard]] std::optional<core::LayerId> known_layer(const core::LayerTable& layers,
                                                       StandardLayer layer);

/// The edit that adds `layer`, with its name and its colour, for when
/// `known_layer` finds none.
[[nodiscard]] geometry::Edit add_standard_layer(StandardLayer layer);

/// An empty design, as Lilivy starts with and File > New makes: its one
/// layer named in the language in use, nothing to undo, nothing to save.
[[nodiscard]] geometry::Document new_document();

}  // namespace lilivy::ui
