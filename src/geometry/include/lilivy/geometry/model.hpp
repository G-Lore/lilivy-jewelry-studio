// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <compare>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

namespace detail {
struct ModelAccess;
}  // namespace detail

/// Names an object of a `Model`. An id is never reused within a model.
class ObjectId final {
public:
    constexpr explicit ObjectId(std::uint32_t value) noexcept : value_{value} {}

    [[nodiscard]] constexpr std::uint32_t value() const noexcept { return value_; }

    friend constexpr auto operator<=>(const ObjectId& lhs, const ObjectId& rhs) noexcept = default;

private:
    std::uint32_t value_;
};

/// An object of the model: a shape on a layer, with the mesh and the edges
/// it is drawn from and the points a click snaps to on it, made when it was
/// added or its shape replaced (`display`).
///
/// `revision` changes with `shape`, `mesh`, `edges` and `snaps`, so that a view can
/// tell an object it already holds from one whose geometry changed: one id
/// and one revision always name the same geometry. An object starts at
/// revision 0; an edit of its geometry (`Edit::replace_shape`) gives it a
/// revision its model has never handed out, and its undo gives back the
/// one before, so a revision is never reused for other geometry. Its layer,
/// and with it its colour and whether it shows, is not geometry and leaves
/// `revision` alone; nor is its role, what it is in the jewel
/// (`core::ObjectRole`), which an edit of its shape keeps.
struct Object {
    ObjectId id;
    std::string name;
    core::LayerId layer;
    Shape shape;
    core::Mesh mesh;
    core::Wireframe edges;
    std::vector<core::SnapCandidate> snaps;
    std::uint32_t revision = 0;
    core::ObjectRole role = core::Plain{};
};

/// Why an edit of the model's objects was rejected.
enum class ModelError : std::uint8_t {
    NoSuchObject,  ///< No object has the id.
    LayerLocked,   ///< The edit would change an object on a locked layer, or put one there.
    GemShape,      ///< The edit would give a gem another shape than its cut's, or another role.
};

/// What the viewport draws of one object: its mesh and edges, in its layer's
/// colour, with the object's id and revision. The mesh and the edges are the
/// model's, valid until the model next changes.
struct DisplayItem {
    ObjectId id;
    std::uint32_t revision;
    std::reference_wrapper<const core::Mesh> mesh;
    std::reference_wrapper<const core::Wireframe> edges;
    core::Rgb colour;
};

/// The objects of a document, in the order they were added.
///
/// Read-only from outside: a model changes only through edit records
/// (`Edit`, in `edit.hpp`), applied by the document's undo stack, so every
/// change can be undone.
class Model final {
public:
    [[nodiscard]] std::span<const Object> objects() const noexcept { return objects_; }

    /// The object `id` names, or `NoSuchObject`. The reference lasts until
    /// the model next changes.
    [[nodiscard]] std::expected<std::reference_wrapper<const Object>, ModelError> object(
        ObjectId id) const noexcept;

    /// Whether any object is on `layer`.
    [[nodiscard]] bool uses(core::LayerId layer) const noexcept;

    /// The objects on visible layers of `layers`, in the model's order, each
    /// in its layer's colour. An object whose layer `layers` does not hold is
    /// left out.
    [[nodiscard]] std::vector<DisplayItem> visible_items(const core::LayerTable& layers) const;

private:
    std::vector<Object> objects_;
    std::uint32_t next_id_ = 0;
    std::uint32_t next_revision_ = 1;  // 0 is every object's first.

    friend struct detail::ModelAccess;
};

}  // namespace lilivy::geometry
