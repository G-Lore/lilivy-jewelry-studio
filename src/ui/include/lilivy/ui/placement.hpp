// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <expected>
#include <optional>
#include <span>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"

namespace lilivy::ui {

/// The smallest box holding what the view draws of the objects `ids` names
/// in `model` (their meshes and edges); none if they draw nothing. An id the
/// model does not hold is passed over.
[[nodiscard]] std::optional<core::Aabb> bounds_of(const geometry::Model& model,
                                                  std::span<const geometry::ObjectId> ids);

/// The middle of `box`: where the gumball sits, and what `rotate` and
/// `scale` turn and scale about by default.
[[nodiscard]] core::Point3 centre_of(const core::Aabb& box) noexcept;

/// One edit that gives every object `ids` names in `model` its shape placed
/// by `placement` (`geometry::transform`), in place (`Edit::replace_shape`,
/// so each keeps its id, name and layer): one group, one undo step, which
/// the document refuses whole if one of them is on a locked layer. What a
/// gumball drag pushes on release, and `move`, `rotate` and `scale`. If the
/// geometry refuses one of the shapes, gives why, for a person to read,
/// and no edit.
[[nodiscard]] std::expected<geometry::Edit, QString> placement_edit(
    const geometry::Model& model, std::span<const geometry::ObjectId> ids,
    const core::Transform& placement);

}  // namespace lilivy::ui
