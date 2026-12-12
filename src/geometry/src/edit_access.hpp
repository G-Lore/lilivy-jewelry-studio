// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: an edit made from a record built by hand,
// for the reader of a document file (native.cpp) alone.

#include <utility>

#include "lilivy/geometry/edit.hpp"

namespace lilivy::geometry::detail {

struct EditAccess {
    /// The edit that adds `record`'s object as it stands. The reader adds a
    /// gem this way, with the solid the file holds rather than one made
    /// again (ADR022), once it has checked that solid against the gem: every
    /// other gem enters through `Edit::add_gem`.
    [[nodiscard]] static Edit add(edits::AddObject record) { return Edit{std::move(record)}; }
};

}  // namespace lilivy::geometry::detail
