// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <span>
#include <vector>

#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/command_form.hpp"

namespace lilivy::ui {

/// Whether `object` is what a slot of `kind` takes: what the commands that
/// have slots take of their selection, and no more.
[[nodiscard]] bool suits(const geometry::Object& object, SlotKind kind);

/// What each of a form's slots holds, in the slots' order: one object at the
/// most, or, for a slot that takes several, any number.
using FilledSlots = std::vector<std::vector<geometry::ObjectId>>;

/// `picked`, objects of `model`, put into `slots`: each, in the order picked,
/// into the first slot it suits that has room. One that finds none is left
/// out.
[[nodiscard]] FilledSlots fill_slots(std::span<const FormSlot> slots, const geometry::Model& model,
                                     std::span<const geometry::ObjectId> picked);

}  // namespace lilivy::ui
