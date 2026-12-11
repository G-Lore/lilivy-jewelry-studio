// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

/// What the edit records change: a document's layers and objects.
struct DocumentState {
    core::LayerTable layers;
    Model model;
};

/// Why an edit was rejected: by the layer table, or by the model.
using EditError = std::variant<core::LayerError, ModelError>;

/// The records an `Edit` holds, one per kind of edit. Each keeps, when it is
/// applied, what it needs to revert; build them through `Edit`'s factories.
namespace edits {

struct AddObject {
    std::string name;
    core::LayerId layer;
    Shape shape;
    core::Mesh mesh;
    core::Wireframe edges;
    std::vector<core::SnapCandidate> snaps;
    core::BodyRole role;
    std::optional<ObjectId> id;  // Minted at the first apply, kept for a redo.
};

/// Swaps its shape, mesh, edges and snaps with the object's at each apply and
/// revert, so it holds whichever the object does not.
struct ReplaceShape {
    ObjectId id;
    Shape shape;
    core::Mesh mesh;
    core::Wireframe edges;
    std::vector<core::SnapCandidate> snaps;
    std::optional<std::uint32_t> revision;  // Minted at the first apply, kept for a redo.
    std::uint32_t previous = 0;
};

/// Swaps its role with the object's at each apply and revert, as
/// `ReplaceShape` swaps geometry, so it holds whichever the object does not.
struct SetRole {
    ObjectId id;
    core::ObjectRole role;
};

struct RemoveObject {
    ObjectId id;
    std::optional<Object> removed;
    std::size_t position = 0;
};

struct MoveToLayer {
    ObjectId id;
    core::LayerId to;
    std::optional<core::LayerId> from;
};

struct AddLayer {
    std::string name;
    core::Rgb colour;
    std::optional<core::Layer> added;  // Set at the first apply: a redo restores it, id and all.
};

struct RenameLayer {
    core::LayerId id;
    std::string name;
    std::string previous;
};

struct RemoveLayer {
    core::LayerId id;
    std::optional<core::Layer> removed;
    std::size_t position = 0;
};

struct SetLayerColour {
    core::LayerId id;
    core::Rgb colour;
    core::Rgb previous{};
};

struct SetLayerVisible {
    core::LayerId id;
    bool visible;
    bool previous = false;
};

struct SetLayerLocked {
    core::LayerId id;
    bool locked;
    bool previous = false;
};

struct SetCurrentLayer {
    core::LayerId id;
    std::optional<core::LayerId> previous;
};

}  // namespace edits

/// One undoable edit of a document: the record `core::UndoStack` keeps.
///
/// A closed set of records, one `std::variant`, rather than an interface:
/// records are plain values, and `std::visit` makes every kind handled. An
/// edit holds one record, or the records of a group in order (`group`).
///
/// A rejected edit leaves the state as it was: each record checks before it
/// changes anything, and a group takes back the records it had applied. The
/// one trace a rejected group leaves is an id minted by an addition it took
/// back, which stays spent, as after an undo: ids are never reused. `revert`
/// must only follow the `apply` that succeeded
/// last, on the state that apply left (the undo stack's order guarantees
/// both). Rules the records keep, beyond the layer table's own:
/// - an object cannot be added to, removed from, moved onto or off, or
///   given a new shape or role on a locked layer (`ModelError::LayerLocked`);
/// - a layer that holds objects cannot be removed (`LayerError::InUse`).
class Edit final {
public:
    /// Adds a shape to `layer`, meshed for display now (`display`, faces and
    /// edges) to within `deflection`, so that a failure of the kernel is
    /// reported before the edit exists. The object takes `role`, a body
    /// role, which holds no gem: no modelling edit makes one.
    [[nodiscard]] static std::expected<Edit, GeometryError> add_object(
        std::string name, core::LayerId layer, const Shape& shape, core::Millimetres deflection,
        core::BodyRole role = core::Plain{});
    /// Gives object `id` `shape` in place of its own, meshed for display now
    /// as `add_object` meshes it, so that a failure of the kernel is reported
    /// before the edit exists. The object keeps its id, name, layer and place
    /// among the objects, and takes a new revision (`Object`); undo gives
    /// back its shape, mesh, edges and revision. Rejected on a locked layer.
    /// The object keeps its role.
    [[nodiscard]] static std::expected<Edit, GeometryError> replace_shape(
        ObjectId id, const Shape& shape, core::Millimetres deflection);
    /// `object` placed by `placement`: its shape (`geometry::transform`,
    /// meshed for display now as `replace_shape` meshes it) and its role
    /// together, so that no caller can move a shape and leave behind what
    /// its role says of its place. A plain or a metal role says nothing of
    /// a place, and stays as it is. Rejected as `replace_shape` is.
    [[nodiscard]] static std::expected<Edit, GeometryError> transform_object(
        const Object& object, const core::Transform& placement, core::Millimetres deflection);
    /// Makes object `id` metal of `alloy`, or plain if `alloy` is none. Not
    /// geometry: its revision stays (`Object`). Rejected on a locked layer.
    [[nodiscard]] static Edit set_metal(ObjectId id, std::optional<core::Alloy> alloy);
    [[nodiscard]] static Edit remove_object(ObjectId id);
    [[nodiscard]] static Edit move_to_layer(ObjectId id, core::LayerId layer);

    [[nodiscard]] static Edit add_layer(std::string name, core::Rgb colour);
    [[nodiscard]] static Edit rename_layer(core::LayerId id, std::string name);
    [[nodiscard]] static Edit remove_layer(core::LayerId id);
    [[nodiscard]] static Edit set_layer_colour(core::LayerId id, core::Rgb colour);
    [[nodiscard]] static Edit set_layer_visible(core::LayerId id, bool visible);
    [[nodiscard]] static Edit set_layer_locked(core::LayerId id, bool locked);
    [[nodiscard]] static Edit set_current_layer(core::LayerId id);

    /// `parts` as one edit, one undo step: applied in order, reverted in
    /// reverse. If one of them is rejected, those before it are reverted,
    /// last first, and its error is the group's: a rejected group, like any
    /// rejected edit, leaves the layers and objects as they were (its
    /// additions' ids stay spent, as the class says). An empty group changes
    /// nothing, but is an edit like any other: pushed, it takes a step of
    /// the history and clears redo, so a caller with no parts should push
    /// nothing. A group may hold groups, and is then the same edit as the
    /// flat group of all their records.
    [[nodiscard]] static Edit group(std::vector<Edit> parts);

    [[nodiscard]] std::expected<void, EditError> apply(DocumentState& state);
    void revert(DocumentState& state);

private:
    using Record =
        std::variant<edits::AddObject, edits::ReplaceShape, edits::SetRole, edits::RemoveObject,
                     edits::MoveToLayer, edits::AddLayer, edits::RenameLayer, edits::RemoveLayer,
                     edits::SetLayerColour, edits::SetLayerVisible, edits::SetLayerLocked,
                     edits::SetCurrentLayer>;

    Edit() = default;
    explicit Edit(Record record);

    /// Applied in order, reverted in reverse. Flat, so that applying a
    /// group of groups needs no recursion.
    std::vector<Record> records_;
};

}  // namespace lilivy::geometry
