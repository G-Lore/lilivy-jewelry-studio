// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/render/optics.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::render {

namespace {

// Fraunhofer's lines, in micrometres: those of gemmology's dispersion (B
// and G) and those of the Abbe number (C and F).
constexpr double kLineB = 0.6867;
constexpr double kLineG = 0.4308;
constexpr double kLineC = 0.6563;
constexpr double kLineF = 0.4861;

/// 1/λ² at `blue` less 1/λ² at `red`: what Cauchy's B is multiplied by to
/// give the difference of the two indices.
constexpr double cauchy_span(double blue, double red) noexcept {
    return (1.0 / (blue * blue)) - (1.0 / (red * red));
}

struct MetalRow {
    core::Alloy alloy;
    LinearRgb colour;
};

// Sources, row by row, in docs/rendering.md §Metals.
constexpr std::array kMetals{
    MetalRow{.alloy = core::Alloy::Gold24k, .colour = {.r = 1.000, .g = 0.773, .b = 0.307}},
    MetalRow{.alloy = core::Alloy::Gold22kYellow, .colour = {.r = 0.984, .g = 0.757, .b = 0.343}},
    MetalRow{.alloy = core::Alloy::Gold18kYellow, .colour = {.r = 0.968, .g = 0.741, .b = 0.378}},
    MetalRow{.alloy = core::Alloy::Gold18kWhite, .colour = {.r = 0.688, .g = 0.635, .b = 0.555}},
    MetalRow{.alloy = core::Alloy::Gold18kRose, .colour = {.r = 0.948, .g = 0.668, .b = 0.486}},
    MetalRow{.alloy = core::Alloy::Gold14kYellow, .colour = {.r = 0.916, .g = 0.750, .b = 0.439}},
    MetalRow{.alloy = core::Alloy::Gold14kWhite, .colour = {.r = 0.673, .g = 0.627, .b = 0.552}},
    MetalRow{.alloy = core::Alloy::Gold14kRose, .colour = {.r = 0.925, .g = 0.634, .b = 0.497}},
    MetalRow{.alloy = core::Alloy::Gold10kYellow, .colour = {.r = 0.849, .g = 0.721, .b = 0.481}},
    MetalRow{.alloy = core::Alloy::Sterling925, .colour = {.r = 0.991, .g = 0.985, .b = 0.974}},
    MetalRow{.alloy = core::Alloy::Platinum950, .colour = {.r = 0.765, .g = 0.730, .b = 0.676}},
    MetalRow{.alloy = core::Alloy::Palladium950, .colour = {.r = 0.734, .g = 0.704, .b = 0.662}},
};

struct GemRow {
    core::GemMaterial material;
    LinearRgb transmitted;
};

/// The depth every row below is given at, near a one-carat round's own.
constexpr core::Millimetres kReferenceDepth{4.0};

constexpr LinearRgb kColourless{.r = 1.0, .g = 1.0, .b = 1.0};

// The project's choice, every row (docs/rendering.md §Gems).
constexpr std::array kGems{
    GemRow{.material = core::GemMaterial::Diamond, .transmitted = kColourless},
    GemRow{.material = core::GemMaterial::Moissanite, .transmitted = kColourless},
    GemRow{.material = core::GemMaterial::CubicZirconia, .transmitted = kColourless},
    GemRow{.material = core::GemMaterial::Ruby, .transmitted = {.r = 0.80, .g = 0.06, .b = 0.14}},
    GemRow{.material = core::GemMaterial::Sapphire,
           .transmitted = {.r = 0.07, .g = 0.16, .b = 0.75}},
    GemRow{.material = core::GemMaterial::Emerald,
           .transmitted = {.r = 0.08, .g = 0.65, .b = 0.27}},
    GemRow{.material = core::GemMaterial::Aquamarine,
           .transmitted = {.r = 0.62, .g = 0.88, .b = 0.95}},
    GemRow{.material = core::GemMaterial::Spinel, .transmitted = {.r = 0.85, .g = 0.16, .b = 0.27}},
    GemRow{.material = core::GemMaterial::Topaz, .transmitted = {.r = 0.45, .g = 0.80, .b = 0.95}},
    GemRow{.material = core::GemMaterial::Quartz, .transmitted = kColourless},
    GemRow{.material = core::GemMaterial::Garnet, .transmitted = {.r = 0.55, .g = 0.05, .b = 0.06}},
    GemRow{.material = core::GemMaterial::Tourmaline,
           .transmitted = {.r = 0.20, .g = 0.62, .b = 0.38}},
    GemRow{.material = core::GemMaterial::Peridot,
           .transmitted = {.r = 0.58, .g = 0.78, .b = 0.14}},
    GemRow{.material = core::GemMaterial::Tanzanite,
           .transmitted = {.r = 0.24, .g = 0.20, .b = 0.80}},
};

// Each table has a row for every value of its enum, in the order of
// `core`'s table, which `core` keeps in enum order: so an index finds it.
constexpr bool metals_match_core() noexcept {
    if (kMetals.size() != core::kAlloys.size()) {
        return false;
    }
    for (std::size_t index = 0; index < kMetals.size(); ++index) {
        if (kMetals.at(index).alloy != core::kAlloys.at(index).alloy) {
            return false;
        }
    }
    return true;
}
static_assert(metals_match_core(), "kMetals must list every alloy, in core's order");

constexpr bool gems_match_core() noexcept {
    if (kGems.size() != core::kGemMaterials.size()) {
        return false;
    }
    for (std::size_t index = 0; index < kGems.size(); ++index) {
        if (kGems.at(index).material != core::kGemMaterials.at(index).material) {
            return false;
        }
    }
    return true;
}
static_assert(gems_match_core(), "kGems must list every gem material, in core's order");

}  // namespace

double abbe_number(core::GemMaterial material) noexcept {
    const core::GemMaterialFacts& gem = core::facts(material);
    const double cauchy_b = gem.dispersion / cauchy_span(kLineG, kLineB);
    return (gem.refractive_index - 1.0) / (cauchy_b * cauchy_span(kLineF, kLineC));
}

LinearRgb metal_colour(core::Alloy alloy) noexcept {
    const auto index = static_cast<std::size_t>(alloy);
    if (index >= kMetals.size()) {
        std::abort();  // An enum value past the table: no factory makes one.
    }
    return kMetals.at(index).colour;
}

Absorption absorption(core::GemMaterial material) noexcept {
    const auto index = static_cast<std::size_t>(material);
    if (index >= kGems.size()) {
        std::abort();  // An enum value past the table: no factory makes one.
    }
    return Absorption{.transmitted = kGems.at(index).transmitted, .depth = kReferenceDepth};
}

}  // namespace lilivy::render
