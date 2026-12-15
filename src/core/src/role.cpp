// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/role.hpp"

#include <expected>
#include <optional>
#include <span>
#include <variant>

#include "lilivy/core/alloy.hpp"

namespace lilivy::core {

std::optional<BodyRole> body_role(const ObjectRole& role) noexcept {
    if (const auto* metal = std::get_if<Metal>(&role)) {
        return BodyRole{*metal};
    }
    if (std::holds_alternative<Plain>(role)) {
        return BodyRole{Plain{}};
    }
    return std::nullopt;
}

std::expected<BodyRole, MixedAlloys> united_role(std::span<const BodyRole> roles) noexcept {
    std::optional<Alloy> alloy;
    for (const BodyRole& role : roles) {
        const auto* metal = std::get_if<Metal>(&role);
        if (metal == nullptr) {
            continue;
        }
        if (!alloy) {
            alloy = metal->alloy;
        } else if (metal->alloy != *alloy) {
            return std::unexpected{MixedAlloys{.first = *alloy, .second = metal->alloy}};
        }
    }
    if (alloy) {
        return BodyRole{Metal{.alloy = *alloy}};
    }
    return BodyRole{Plain{}};
}

}  // namespace lilivy::core
