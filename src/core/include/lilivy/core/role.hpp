// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <variant>

#include "lilivy/core/alloy.hpp"

namespace lilivy::core {

/// An object that is nothing in particular in the jewel: a guide curve, a
/// cutter, a part not yet given a metal.
struct Plain {
    friend constexpr bool operator==(const Plain&, const Plain&) noexcept = default;
};

/// An object to be cast in `alloy`.
struct Metal {
    Alloy alloy;

    friend constexpr bool operator==(const Metal&, const Metal&) noexcept = default;
};

/// What an object is in the jewel. Not geometry: it says what the shape is
/// made of, and changing it leaves the shape alone. A gem joins it later.
using ObjectRole = std::variant<Plain, Metal>;

/// The roles a body made by modelling (an addition, a boolean, a fillet)
/// may take. It holds no gem, and never will: a gem comes only from the
/// gem library, so no boolean can make one.
using BodyRole = std::variant<Plain, Metal>;

}  // namespace lilivy::core
