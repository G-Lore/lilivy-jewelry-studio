// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string_view>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"

namespace lilivy::ui {

/// The colour for a layer about to be added to `layers`: the next of a
/// palette of colours distinct from each other and from the Default
/// layer's gold, taken in turn by how many layers there are: the same in
/// every theme, since the design's file keeps it (ADR029). Every way of
/// adding a layer picks it here, so that they all agree.
[[nodiscard]] core::Rgb new_layer_colour(const core::LayerTable& layers);

/// The layer every new gem goes on, made by the `gem` command when the
/// document has none, by its English name (`standard_layer_name` has it in
/// the language in use; so for the two below), and its colour: a light neutral, the near-white of a
/// diamond, that shows a stone apart from the Default layer's gold, which
/// would hide it.
inline constexpr std::string_view kGemsLayer = "Gems";
inline constexpr core::Rgb kGemsLayerColour{.red = 226, .green = 232, .blue = 238};

/// The layer every new cutter goes on, made by the `cutter` command when
/// the document has none, and its colour: a muted red, what is to be taken
/// away, apart from the metal's gold and the stones' near-white.
inline constexpr std::string_view kCuttersLayer = "Cutters";
inline constexpr core::Rgb kCuttersLayerColour{.red = 200, .green = 92, .blue = 80};

/// The layer every new setting goes on (a head, ADR025), made by the
/// command that makes the first when the document has none, and its
/// colour: a cool grey, white metal not yet given an alloy, apart from the
/// Default layer's gold, the stones' near-white and the cutters' red.
inline constexpr std::string_view kSettingsLayer = "Settings";
inline constexpr core::Rgb kSettingsLayerColour{.red = 150, .green = 160, .blue = 172};

}  // namespace lilivy::ui
