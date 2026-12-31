// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/edit.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <format>
#include <iterator>
#include <optional>
#include <ranges>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/name.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/display.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/gem.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/transform.hpp"
#include "model_access.hpp"

namespace lilivy::geometry {

namespace {

using core::LayerError;
using core::LayerId;
using detail::ModelAccess;

std::unexpected<EditError> reject(EditError error) noexcept { return std::unexpected(error); }

std::expected<void, EditError> lift(std::expected<void, LayerError> result) noexcept {
    return result.transform_error([](LayerError error) { return EditError{error}; });
}

/// Checks the result of a revert's call into the layer table. A revert takes
/// back the apply that succeeded last, on the state that apply left, so the
/// table cannot reject it: a rejection is a bug in a record, and the program
/// stops rather than go on with a document that no longer matches its
/// history.
template <typename T>
void must_succeed(const std::expected<T, LayerError>& result) noexcept {
    if (!result) {
        std::abort();
    }
}

std::vector<Object>::iterator find_object(Model& model, ObjectId id) noexcept {
    return std::ranges::find(ModelAccess::objects(model), id, &Object::id);
}

/// The object `id` names, which a revert's apply left in the model.
Object& existing_object(Model& model, ObjectId id) noexcept {
    const auto found = find_object(model, id);
    if (found == ModelAccess::objects(model).end()) {
        std::abort();  // A bug in a record, as in must_succeed.
    }
    return *found;
}

/// Whether `object` is a gem, whose shape and role only its placement changes.
bool is_gem(const Object& object) noexcept {
    return std::holds_alternative<core::Gem>(object.role);
}

// --- Objects ---------------------------------------------------------------

std::expected<void, EditError> apply_record(edits::AddObject& record, DocumentState& state) {
    if (!state.layers.layer(record.layer)) {
        return reject(LayerError::NoSuchLayer);
    }
    if (state.layers.is_locked(record.layer)) {
        return reject(ModelError::LayerLocked);
    }
    if (!record.id) {
        record.id = ModelAccess::mint(state.model);
    }
    // The object moves into the model, and back into the record on revert.
    ModelAccess::objects(state.model)
        .push_back(Object{.id = *record.id,
                          .name = std::move(record.name),
                          .layer = record.layer,
                          .shape = std::move(record.shape),
                          .mesh = std::move(record.mesh),
                          .edges = std::move(record.edges),
                          .snaps = std::move(record.snaps),
                          .revision = 0,
                          .role = record.role});
    return {};
}

void revert_record(edits::AddObject& record, DocumentState& state) {
    if (!record.id) {
        std::abort();  // A bug in a record, as in must_succeed.
    }
    Object& added = existing_object(state.model, *record.id);
    record.name = std::move(added.name);
    record.shape = std::move(added.shape);
    record.mesh = std::move(added.mesh);
    record.edges = std::move(added.edges);
    record.snaps = std::move(added.snaps);
    // The erase is what takes the object, and its mesh, out of the model.
    std::erase_if(ModelAccess::objects(state.model),
                  [&record](const Object& object) { return object.id == *record.id; });
}

/// Swaps the geometry (shape, mesh, edges and snaps) of `record` and
/// `object`, which an apply and the revert after it both do.
void swap_geometry(edits::ReplaceShape& record, Object& object) noexcept {
    std::swap(record.shape, object.shape);
    std::swap(record.mesh, object.mesh);
    std::swap(record.edges, object.edges);
    std::swap(record.snaps, object.snaps);
}

std::expected<void, EditError> apply_record(edits::ReplaceShape& record, DocumentState& state) {
    const auto found = find_object(state.model, record.id);
    if (found == ModelAccess::objects(state.model).end()) {
        return reject(ModelError::NoSuchObject);
    }
    if (state.layers.is_locked(found->layer)) {
        return reject(ModelError::LayerLocked);
    }
    if (!record.role && is_gem(*found)) {
        return reject(ModelError::GemShape);
    }
    if (!record.revision) {
        record.revision = ModelAccess::mint_revision(state.model);
    }
    swap_geometry(record, *found);
    record.previous = found->revision;
    if (record.role) {
        std::swap(*record.role, found->role);
    }
    found->revision = *record.revision;
    return {};
}

void revert_record(edits::ReplaceShape& record, DocumentState& state) {
    Object& replaced = existing_object(state.model, record.id);
    swap_geometry(record, replaced);
    if (record.role) {
        std::swap(*record.role, replaced.role);
    }
    replaced.revision = record.previous;
}

std::expected<void, EditError> apply_record(edits::SetRole& record, DocumentState& state) {
    const auto found = find_object(state.model, record.id);
    if (found == ModelAccess::objects(state.model).end()) {
        return reject(ModelError::NoSuchObject);
    }
    if (state.layers.is_locked(found->layer)) {
        return reject(ModelError::LayerLocked);
    }
    if (is_gem(*found) || std::holds_alternative<core::Gem>(record.role)) {
        return reject(ModelError::GemShape);
    }
    std::swap(record.role, found->role);
    return {};
}

void revert_record(edits::SetRole& record, DocumentState& state) {
    std::swap(record.role, existing_object(state.model, record.id).role);
}

std::expected<void, EditError> apply_record(edits::RemoveObject& record, DocumentState& state) {
    auto& objects = ModelAccess::objects(state.model);
    const auto found = find_object(state.model, record.id);
    if (found == objects.end()) {
        return reject(ModelError::NoSuchObject);
    }
    if (state.layers.is_locked(found->layer)) {
        return reject(ModelError::LayerLocked);
    }
    record.position = static_cast<std::size_t>(std::distance(objects.begin(), found));
    record.removed = std::move(*found);
    objects.erase(found);
    return {};
}

void revert_record(edits::RemoveObject& record, DocumentState& state) {
    auto& objects = ModelAccess::objects(state.model);
    if (!record.removed) {
        std::abort();  // A bug in a record, as in must_succeed.
    }
    const auto at = std::min(record.position, objects.size());
    objects.insert(objects.begin() + static_cast<std::ptrdiff_t>(at), *std::move(record.removed));
    record.removed.reset();
}

std::expected<void, EditError> apply_record(edits::MoveToLayer& record, DocumentState& state) {
    const auto found = find_object(state.model, record.id);
    if (found == ModelAccess::objects(state.model).end()) {
        return reject(ModelError::NoSuchObject);
    }
    if (!state.layers.layer(record.to)) {
        return reject(LayerError::NoSuchLayer);
    }
    if (state.layers.is_locked(found->layer) || state.layers.is_locked(record.to)) {
        return reject(ModelError::LayerLocked);
    }
    record.from = found->layer;
    found->layer = record.to;
    return {};
}

void revert_record(const edits::MoveToLayer& record, DocumentState& state) {
    if (!record.from) {
        std::abort();  // A bug in a record, as in must_succeed.
    }
    existing_object(state.model, record.id).layer = *record.from;
}

// --- Layers ----------------------------------------------------------------

std::expected<void, EditError> apply_record(edits::AddLayer& record, DocumentState& state) {
    if (record.added) {
        // A redo: the layer comes back under the id it was first given, which
        // the edits after it in the history name.
        return lift(state.layers.restore(*record.added, state.layers.layers().size()));
    }
    const auto added = state.layers.add(record.name, record.colour);
    if (!added) {
        return reject(added.error());
    }
    record.added = state.layers.layer(*added)->get();
    return {};
}

void revert_record(const edits::AddLayer& record, DocumentState& state) {
    if (!record.added) {
        std::abort();  // A bug in a record, as in must_succeed.
    }
    // Nothing after the addition is left to use it, or to make it current.
    must_succeed(state.layers.remove(record.added->id, [](LayerId) { return false; }));
}

std::expected<void, EditError> apply_record(edits::RenameLayer& record, DocumentState& state) {
    const auto layer = state.layers.layer(record.id);
    if (!layer) {
        return reject(layer.error());
    }
    std::string previous = layer->get().name;
    auto renamed = state.layers.rename(record.id, record.name);
    if (renamed) {
        record.previous = std::move(previous);
    }
    return lift(renamed);
}

void revert_record(const edits::RenameLayer& record, DocumentState& state) {
    must_succeed(state.layers.rename(record.id, record.previous));
}

std::expected<void, EditError> apply_record(edits::RemoveLayer& record, DocumentState& state) {
    const auto position = state.layers.position(record.id);
    auto removed =
        state.layers.remove(record.id, [&state](LayerId layer) { return state.model.uses(layer); });
    if (!removed) {
        return reject(removed.error());
    }
    record.position = position.value_or(0);
    record.removed = *std::move(removed);
    return {};
}

void revert_record(edits::RemoveLayer& record, DocumentState& state) {
    if (!record.removed) {
        std::abort();  // A bug in a record, as in must_succeed.
    }
    must_succeed(state.layers.restore(*std::move(record.removed), record.position));
    record.removed.reset();
}

std::expected<void, EditError> apply_record(edits::SetLayerColour& record, DocumentState& state) {
    const auto layer = state.layers.layer(record.id);
    if (!layer) {
        return reject(layer.error());
    }
    record.previous = layer->get().colour;
    return lift(state.layers.set_colour(record.id, record.colour));
}

void revert_record(const edits::SetLayerColour& record, DocumentState& state) {
    must_succeed(state.layers.set_colour(record.id, record.previous));
}

std::expected<void, EditError> apply_record(edits::SetLayerVisible& record, DocumentState& state) {
    const auto layer = state.layers.layer(record.id);
    if (!layer) {
        return reject(layer.error());
    }
    record.previous = layer->get().visible;
    return lift(state.layers.set_visible(record.id, record.visible));
}

void revert_record(const edits::SetLayerVisible& record, DocumentState& state) {
    must_succeed(state.layers.set_visible(record.id, record.previous));
}

std::expected<void, EditError> apply_record(edits::SetLayerLocked& record, DocumentState& state) {
    const auto layer = state.layers.layer(record.id);
    if (!layer) {
        return reject(layer.error());
    }
    record.previous = layer->get().locked;
    return lift(state.layers.set_locked(record.id, record.locked));
}

void revert_record(const edits::SetLayerLocked& record, DocumentState& state) {
    must_succeed(state.layers.set_locked(record.id, record.previous));
}

std::expected<void, EditError> apply_record(edits::SetCurrentLayer& record, DocumentState& state) {
    const LayerId previous = state.layers.current();
    auto set = state.layers.set_current(record.id);
    if (set) {
        record.previous = previous;
    }
    return lift(set);
}

void revert_record(const edits::SetCurrentLayer& record, DocumentState& state) {
    if (!record.previous) {
        std::abort();  // A bug in a record, as in must_succeed.
    }
    must_succeed(state.layers.set_current(*record.previous));
}

}  // namespace

Edit::Edit(Record record) { records_.push_back(std::move(record)); }

namespace {

/// The record that gives object `id` `shape`, meshed for display now, and
/// `role` with it if there is one.
std::expected<edits::ReplaceShape, GeometryError> replacing(ObjectId id, const Shape& shape,
                                                            core::Millimetres deflection,
                                                            std::optional<core::ObjectRole> role) {
    auto drawn = display(shape, deflection);
    if (!drawn) {
        return std::unexpected(std::move(drawn).error());
    }
    return edits::ReplaceShape{.id = id,
                               .shape = shape,
                               .mesh = std::move(drawn->mesh),
                               .edges = std::move(drawn->edges),
                               .snaps = std::move(drawn->snaps),
                               .revision = std::nullopt,
                               .previous = 0,
                               .role = role};
}

/// Why `gem` cannot be placed by `placement`, for a person to read.
GeometryError unplaceable(const core::Gem& gem, const core::Transform& placement,
                          core::GemError error) {
    if (error == core::GemError::SizeOutOfRange) {
        // A scale down takes the width below the range first, a scale up
        // the length above it.
        const double factor = placement.scale_factor();
        const core::Millimetres side = factor < 1.0 ? gem.size().width() : gem.size().length();
        return GeometryError{
            .kind = GeometryErrorKind::InvalidArgument,
            .message = core::Message{
                core::marked("Message",
                             "a gem must be %1 to %2 mm across, and this one would be %3 mm"),
                core::GemSize::kMinimum, core::GemSize::kMaximum,
                std::format("{:.3f}", side.value() * factor)}};
    }
    return GeometryError{.kind = GeometryErrorKind::InvalidArgument,
                         .message = core::phrase("Message", "the gem's place would not be finite")};
}

/// Why no object can be named `name`, if none can: a design with one could
/// not be saved.
std::optional<GeometryError> unnameable(const std::string& name) {
    return core::name_refusal(name).transform([](const core::Message& why) {
        return GeometryError{
            .kind = GeometryErrorKind::InvalidArgument,
            //: %1 is what is wrong with the name ("holds a control character").
            .message = core::Message{core::marked("Message", "the object's name %1"), why}};
    });
}

}  // namespace

std::expected<Edit, GeometryError> Edit::add_object(std::string name, core::LayerId layer,
                                                    const Shape& shape,
                                                    core::Millimetres deflection,
                                                    core::BodyRole role) {
    if (auto refused = unnameable(name)) {
        return std::unexpected(*std::move(refused));
    }
    auto drawn = display(shape, deflection);
    if (!drawn) {
        return std::unexpected(std::move(drawn).error());
    }
    // Every body role is an object role.
    return Edit{edits::AddObject{
        .name = std::move(name),
        .layer = layer,
        .shape = shape,
        .mesh = std::move(drawn->mesh),
        .edges = std::move(drawn->edges),
        .snaps = std::move(drawn->snaps),
        .role = std::visit([](const auto& body) { return core::ObjectRole{body}; }, role),
        .id = std::nullopt}};
}

std::expected<Edit, GeometryError> Edit::add_gem(std::string name, core::LayerId layer,
                                                 const core::Gem& gem,
                                                 core::Millimetres deflection) {
    if (auto refused = unnameable(name)) {
        return std::unexpected(*std::move(refused));
    }
    auto shape = make_gem(gem);
    if (!shape) {
        return std::unexpected(std::move(shape).error());
    }
    auto drawn = display(*shape, deflection);
    if (!drawn) {
        return std::unexpected(std::move(drawn).error());
    }
    return Edit{edits::AddObject{.name = std::move(name),
                                 .layer = layer,
                                 .shape = *std::move(shape),
                                 .mesh = std::move(drawn->mesh),
                                 .edges = std::move(drawn->edges),
                                 .snaps = std::move(drawn->snaps),
                                 .role = gem,
                                 .id = std::nullopt}};
}

std::expected<Edit, GeometryError> Edit::replace_shape(ObjectId id, const Shape& shape,
                                                       core::Millimetres deflection) {
    return replacing(id, shape, deflection, std::nullopt).transform([](edits::ReplaceShape record) {
        return Edit{std::move(record)};
    });
}

std::expected<Edit, GeometryError> Edit::transform_object(const Object& object,
                                                          const core::Transform& placement,
                                                          core::Millimetres deflection) {
    // A plain or a metal role holds no place: the shape alone moves, and
    // `ReplaceShape` keeps the role. A gem does: its frame and size are
    // placed, and its solid made again from the placed gem, so the two
    // never part. Moving the solid instead would not do: a gem's girdle has
    // a floor (`core::Gem::kMinimumGirdle`) that a scale of its solid does
    // not keep.
    std::optional<core::Gem> placed;
    if (const auto* gem = std::get_if<core::Gem>(&object.role)) {
        auto moved = core::transformed(*gem, placement);
        if (!moved) {
            return std::unexpected(unplaceable(*gem, placement, moved.error()));
        }
        placed = *moved;
    }
    auto shape = placed ? make_gem(*placed) : transform(object.shape, placement);
    if (!shape) {
        return std::unexpected(std::move(shape).error());
    }
    std::optional<core::ObjectRole> role;
    if (placed) {
        role = core::ObjectRole{*placed};
    }
    return replacing(object.id, *shape, deflection, role).transform([](edits::ReplaceShape record) {
        return Edit{std::move(record)};
    });
}

Edit Edit::set_metal(ObjectId id, std::optional<core::Alloy> alloy) {
    return Edit{edits::SetRole{.id = id,
                               .role = alloy ? core::ObjectRole{core::Metal{.alloy = *alloy}}
                                             : core::ObjectRole{core::Plain{}}}};
}

Edit Edit::remove_object(ObjectId id) {
    return Edit{edits::RemoveObject{.id = id, .removed = std::nullopt, .position = 0}};
}

Edit Edit::move_to_layer(ObjectId id, core::LayerId layer) {
    return Edit{edits::MoveToLayer{.id = id, .to = layer, .from = std::nullopt}};
}

Edit Edit::add_layer(std::string name, core::Rgb colour) {
    return Edit{edits::AddLayer{.name = std::move(name), .colour = colour, .added = std::nullopt}};
}

Edit Edit::rename_layer(core::LayerId id, std::string name) {
    return Edit{edits::RenameLayer{.id = id, .name = std::move(name), .previous = {}}};
}

Edit Edit::remove_layer(core::LayerId id) {
    return Edit{edits::RemoveLayer{.id = id, .removed = std::nullopt, .position = 0}};
}

Edit Edit::set_layer_colour(core::LayerId id, core::Rgb colour) {
    return Edit{edits::SetLayerColour{.id = id, .colour = colour, .previous = colour}};
}

Edit Edit::set_layer_visible(core::LayerId id, bool visible) {
    return Edit{edits::SetLayerVisible{.id = id, .visible = visible, .previous = visible}};
}

Edit Edit::set_layer_locked(core::LayerId id, bool locked) {
    return Edit{edits::SetLayerLocked{.id = id, .locked = locked, .previous = locked}};
}

Edit Edit::set_current_layer(core::LayerId id) {
    return Edit{edits::SetCurrentLayer{.id = id, .previous = std::nullopt}};
}

Edit Edit::group(std::vector<Edit> parts) {
    // The records of every part, in order: a group of groups is the same
    // edit as one flat group, and applying it needs no recursion.
    Edit grouped;
    for (Edit& part : parts) {
        std::ranges::move(part.records_, std::back_inserter(grouped.records_));
    }
    return grouped;
}

std::expected<void, EditError> Edit::apply(DocumentState& state) {
    for (auto applying = records_.begin(); applying != records_.end(); ++applying) {
        auto applied =
            std::visit([&state](auto& record) { return apply_record(record, state); }, *applying);
        if (!applied) {
            // Each record before this one was applied: take them back, last
            // first, so that each revert finds the state its apply left.
            for (auto reverting = std::make_reverse_iterator(applying);
                 reverting != records_.rend(); ++reverting) {
                std::visit([&state](auto& record) { revert_record(record, state); }, *reverting);
            }
            return applied;
        }
    }
    return {};
}

void Edit::revert(DocumentState& state) {
    for (auto& reverting : std::ranges::reverse_view(records_)) {
        std::visit([&state](auto& record) { revert_record(record, state); }, reverting);
    }
}

}  // namespace lilivy::geometry
