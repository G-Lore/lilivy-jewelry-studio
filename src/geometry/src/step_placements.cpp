// SPDX-License-Identifier: GPL-3.0-or-later
#include "step_placements.hpp"

#include <Interface_InterfaceModel.hxx>
#include <Standard_Handle.hxx>
#include <Standard_Transient.hxx>
#include <StepBasic_ProductDefinition.hxx>
#include <StepRepr_MappedItem.hxx>
#include <StepRepr_NextAssemblyUsageOccurrence.hxx>
#include <StepRepr_ProductDefinitionShape.hxx>
#include <StepRepr_PropertyDefinition.hxx>
#include <StepRepr_Representation.hxx>
#include <StepRepr_RepresentationItem.hxx>
#include <StepRepr_RepresentationMap.hxx>
#include <StepRepr_ShapeRepresentationRelationship.hxx>
#include <StepShape_ContextDependentShapeRepresentation.hxx>
#include <StepShape_ShapeDefinitionRepresentation.hxx>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include "expansion.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/interchange.hpp"

namespace lilivy::geometry::detail {

namespace {

/// The number of `entity` in `model`, from 0, if it is of the model.
std::optional<std::size_t> number_of(const Interface_InterfaceModel& model,
                                     const opencascade::handle<Standard_Transient>& entity) {
    const int number = entity.IsNull() ? 0 : model.Number(entity);
    return number > 0 ? std::optional{static_cast<std::size_t>(number) - 1} : std::nullopt;
}

/// What each entity of a model leads to, by their numbers.
using Links = std::unordered_map<std::size_t, std::vector<std::size_t>>;

/// What places a product in another, besides what the usage that does it says.
struct Shapes {
    /// The products whose shape each representation is.
    Links products;
    /// The representations each usage is drawn with: where the kernel looks
    /// for the product it places, whatever the usage names.
    Links representations;
};

Shapes shapes_of(const Interface_InterfaceModel& model) {
    Shapes found;
    const auto link = [&model](Links& links, const auto& from, const auto& to) {
        const auto start = number_of(model, from);
        const auto end = number_of(model, to);
        if (start && end) {
            links[*start].push_back(*end);
        }
    };
    for (int number = 1; number <= model.NbEntities(); ++number) {
        const opencascade::handle<Standard_Transient>& entity = model.Value(number);
        using Shown = StepShape_ShapeDefinitionRepresentation;
        using Placed = StepShape_ContextDependentShapeRepresentation;
        if (const auto shown = opencascade::handle<Shown>::DownCast(entity); !shown.IsNull()) {
            const auto property = shown->Definition().PropertyDefinition();
            if (!property.IsNull()) {
                link(found.products, shown->UsedRepresentation(),
                     property->Definition().ProductDefinition());
            }
        } else if (const auto placed = opencascade::handle<Placed>::DownCast(entity);
                   !placed.IsNull() && !placed->RepresentedProductRelation().IsNull() &&
                   !placed->RepresentationRelation().IsNull()) {
            const auto usage =
                placed->RepresentedProductRelation()->Definition().ProductDefinitionRelationship();
            link(found.representations, usage, placed->RepresentationRelation()->Rep1());
            link(found.representations, usage, placed->RepresentationRelation()->Rep2());
        }
    }
    return found;
}

/// What the file places, a part for each entity of the model by its number:
/// products in products, and representations in representations.
struct Placements {
    Parts products;
    Parts representations;
};

/// Notes what `usage`, the `number`th entity, places in the product it relates:
/// the product it names, and those its representations are the shape of. Each
/// once, for in most files they are one.
void place_used(const Interface_InterfaceModel& model, const Shapes& shapes, std::size_t number,
                const StepRepr_NextAssemblyUsageOccurrence& usage, Parts& products) {
    const auto whole = number_of(model, usage.RelatingProductDefinition());
    if (!whole) {
        return;
    }
    std::vector<std::size_t> placed;
    if (const auto named = number_of(model, usage.RelatedProductDefinition())) {
        placed.push_back(*named);
    }
    if (const auto drawn = shapes.representations.find(number);
        drawn != shapes.representations.end()) {
        // One of the two representations is the whole's own: one more that is
        // places it in itself.
        bool own = true;
        for (const std::size_t representation : drawn->second) {
            const auto of = shapes.products.find(representation);
            if (of == shapes.products.end()) {
                continue;
            }
            std::ranges::copy_if(of->second, std::back_inserter(placed),
                                 [&whole, &own](std::size_t product) {
                                     return product != *whole || !std::exchange(own, false);
                                 });
        }
    }
    std::ranges::sort(placed);
    const auto repeated = std::ranges::unique(placed);
    placed.erase(repeated.begin(), repeated.end());
    std::ranges::copy(placed, std::back_inserter(products.at(*whole)));
}

/// Notes the representations that the mapped items of `whole`, the `number`th
/// entity, place in it.
void place_mapped(const Interface_InterfaceModel& model, std::size_t number,
                  const StepRepr_Representation& whole, Parts& representations) {
    if (whole.Items().IsNull()) {
        return;
    }
    for (int index = 1; index <= whole.NbItems(); ++index) {
        const auto item =
            opencascade::handle<StepRepr_MappedItem>::DownCast(whole.ItemsValue(index));
        if (item.IsNull() || item->MappingSource().IsNull()) {
            continue;
        }
        if (const auto mapped = number_of(model, item->MappingSource()->MappedRepresentation())) {
            representations.at(number).push_back(*mapped);
        }
    }
}

Placements placements_of(const Interface_InterfaceModel& model) {
    const auto count = static_cast<std::size_t>(model.NbEntities());
    const Shapes shapes = shapes_of(model);
    Placements found{.products = Parts(count), .representations = Parts(count)};
    for (std::size_t number = 0; number < count; ++number) {
        const opencascade::handle<Standard_Transient>& entity =
            model.Value(static_cast<int>(number) + 1);
        using Usage = StepRepr_NextAssemblyUsageOccurrence;
        if (const auto usage = opencascade::handle<Usage>::DownCast(entity); !usage.IsNull()) {
            place_used(model, shapes, number, *usage, found.products);
        } else if (const auto whole =
                       opencascade::handle<StepRepr_Representation>::DownCast(entity);
                   !whole.IsNull()) {
            place_mapped(model, number, *whole, found.representations);
        }
    }
    return found;
}

}  // namespace

core::Message too_many_placed() {
    return core::Message{
        core::marked("Message", "it places more than %1 parts, the most a STEP import takes"),
        kStepInstanceCap};
}

std::optional<core::Message> placement_refusal(const STEPCAFControl_Reader& reader) {
    const opencascade::handle<Interface_InterfaceModel> model = reader.Reader().Model();
    if (model.IsNull()) {
        return std::nullopt;  // Nothing to place: the kernel says so.
    }
    const Placements found = placements_of(*model);
    for (const Parts* const parts : {&found.products, &found.representations}) {
        // Every entity is a part of its own here, most of them of nothing, so
        // the cap is theirs and what they place.
        const auto whole = expansion_of(*parts, parts->size() + kStepInstanceCap + 1);
        if (!whole) {
            return core::phrase("Message", "an assembly in the file holds itself");
        }
        if (whole->depth > kStepNestingCap) {
            return core::Message{
                core::marked("Message",
                             "its assemblies nest deeper than %1, the most a STEP import takes"),
                kStepNestingCap};
        }
        if (whole->leaves > parts->size() + kStepInstanceCap) {
            return too_many_placed();
        }
    }
    return std::nullopt;
}

}  // namespace lilivy::geometry::detail
