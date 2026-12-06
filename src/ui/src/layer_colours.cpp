// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/layer_colours.hpp"

#include <array>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"

namespace lilivy::ui {
namespace {

constexpr std::array kNewLayerColours{
    core::Rgb{.red = 192, .green = 192, .blue = 200},  // white metal
    core::Rgb{.red = 200, .green = 40, .blue = 60},    // ruby
    core::Rgb{.red = 40, .green = 90, .blue = 200},    // sapphire
    core::Rgb{.red = 30, .green = 150, .blue = 80},    // emerald
    core::Rgb{.red = 183, .green = 110, .blue = 121},  // rose gold
    core::Rgb{.red = 140, .green = 80, .blue = 170},   // amethyst
};

}  // namespace

core::Rgb new_layer_colour(const core::LayerTable& layers) {
    // The table is never empty, so the first added layer takes the first colour.
    return kNewLayerColours.at((layers.layers().size() - 1) % kNewLayerColours.size());
}

}  // namespace lilivy::ui
