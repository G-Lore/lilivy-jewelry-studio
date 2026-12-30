// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/form_slots.hpp"

#include <cstddef>
#include <span>
#include <utility>
#include <variant>

#include "lilivy/core/gem.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/sweep.hpp"
#include "lilivy/ui/command_form.hpp"

namespace lilivy::ui {

bool suits(const geometry::Object& object, SlotKind kind) {
    const bool gem = std::holds_alternative<core::Gem>(object.role);
    switch (kind) {
        case SlotKind::Body:
            return !gem && !geometry::is_curve(object.shape);
        case SlotKind::Solid:
            return !gem && geometry::is_solids(object.shape);
        case SlotKind::Curve:
            return geometry::is_curve(object.shape);
        case SlotKind::FlatClosedCurve:
            return geometry::is_flat_closed_curve(object.shape);
        case SlotKind::Gem:
            return gem;
    }
    std::unreachable();
}

FilledSlots fill_slots(std::span<const FormSlot> slots, const geometry::Model& model,
                       std::span<const geometry::ObjectId> picked) {
    FilledSlots filled(slots.size());
    for (const geometry::ObjectId id : picked) {
        const auto object = model.object(id);
        if (!object) {
            continue;
        }
        for (std::size_t index = 0; index < slots.size(); ++index) {
            const bool room = slots[index].several || filled[index].empty();
            if (room && suits(object->get(), slots[index].kind)) {
                filled[index].push_back(id);
                break;
            }
        }
    }
    return filled;
}

}  // namespace lilivy::ui
