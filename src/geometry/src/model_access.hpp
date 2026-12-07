// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the way into a Model's objects, for the
// edit records (edit.cpp) alone. Every other change to a model goes through
// them, and so through the undo stack.

#include <cstdint>
#include <vector>

#include "lilivy/geometry/model.hpp"

namespace lilivy::geometry::detail {

struct ModelAccess {
    [[nodiscard]] static std::vector<Object>& objects(Model& model) noexcept {
        return model.objects_;
    }

    /// A new id, never handed out before by `model`.
    [[nodiscard]] static ObjectId mint(Model& model) noexcept {
        const ObjectId id{model.next_id_};
        ++model.next_id_;
        return id;
    }

    /// A revision never handed out before by `model`, nor held by an
    /// object it was added with.
    [[nodiscard]] static std::uint32_t mint_revision(Model& model) noexcept {
        const std::uint32_t revision = model.next_revision_;
        ++model.next_revision_;
        return revision;
    }
};

}  // namespace lilivy::geometry::detail
