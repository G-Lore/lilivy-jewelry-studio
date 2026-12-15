// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <optional>
#include <span>
#include <variant>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/gem.hpp"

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
/// made of, and changing it leaves the shape alone. A `Gem` is the one role
/// that holds a place: its frame says where the stone sits, so whatever
/// moves the shape moves the gem with it (ADR022).
using ObjectRole = std::variant<Plain, Metal, Gem>;

/// The roles a body made by modelling (an addition, a boolean, a fillet)
/// may take. It holds no gem, and never will: a gem comes only from the
/// gem library, so no boolean can make one.
using BodyRole = std::variant<Plain, Metal>;

/// `role` as a body role, or none for a gem, which no modelling makes.
[[nodiscard]] std::optional<BodyRole> body_role(const ObjectRole& role) noexcept;

/// Why bodies could not be made one: two of them are metal of different
/// alloys, `first` the first metal's and `second` the first that differs.
struct MixedAlloys {
    Alloy first;
    Alloy second;

    friend constexpr bool operator==(const MixedAlloys&, const MixedAlloys&) noexcept = default;
};

/// The role of one body made of `roles`, as a union or an intersection
/// makes one whatever the order: metal if any is metal and every metal one
/// is of the same alloy, plain if none is metal (or there are none), and
/// refused when two metal ones are of different alloys.
[[nodiscard]] std::expected<BodyRole, MixedAlloys> united_role(
    std::span<const BodyRole> roles) noexcept;

}  // namespace lilivy::core
