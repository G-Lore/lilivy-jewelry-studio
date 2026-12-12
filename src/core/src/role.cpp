// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/role.hpp"

#include <optional>
#include <variant>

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

}  // namespace lilivy::core
