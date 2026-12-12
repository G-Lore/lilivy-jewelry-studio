// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/gem_material.hpp"

#include <cstddef>
#include <cstdlib>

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

}  // namespace lilivy::core
