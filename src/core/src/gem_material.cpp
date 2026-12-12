// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/gem_material.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <string_view>

#include "keys.hpp"

namespace lilivy::core {

namespace {

// The table is in enum order, so that `facts` can index it.
constexpr bool in_enum_order() noexcept {
    for (std::size_t index = 0; index < kGemMaterials.size(); ++index) {
        if (static_cast<std::size_t>(kGemMaterials.at(index).material) != index) {
            return false;
        }
    }
    return true;
}
static_assert(in_enum_order(), "kGemMaterials must list the materials in enum order");

}  // namespace

const GemMaterialFacts& facts(GemMaterial material) noexcept {
    const auto index = static_cast<std::size_t>(material);
    if (index >= kGemMaterials.size()) {
        std::abort();  // An enum value past the table: no factory makes one.
    }
    return kGemMaterials.at(index);
}

std::optional<GemMaterial> parse_gem_material(std::string_view key) noexcept {
    // An index rather than the iterator itself, as `parse_alloy` explains.
    const auto index = static_cast<std::size_t>(std::ranges::distance(
        kGemMaterials.begin(),
        std::ranges::find_if(kGemMaterials, [key](const GemMaterialFacts& each) {
            return detail::same_letters(key, each.key);
        })));
    if (index >= kGemMaterials.size()) {
        return std::nullopt;
    }
    return kGemMaterials.at(index).material;
}

}  // namespace lilivy::core
