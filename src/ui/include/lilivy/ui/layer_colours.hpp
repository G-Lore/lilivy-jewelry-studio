// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"

namespace lilivy::ui {

/// The colour for a layer about to be added to `layers`: the next of a
/// palette of colours distinct from each other and from the Default
/// layer's gold, readable against the viewport background, taken in turn
/// by how many layers there are. Every way of adding a layer picks it
/// here, so that they all agree.
[[nodiscard]] core::Rgb new_layer_colour(const core::LayerTable& layers);

}  // namespace lilivy::ui
