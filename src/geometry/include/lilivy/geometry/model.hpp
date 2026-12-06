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

/// An object of the model: a shape on a layer, with the mesh it is drawn
/// from, tessellated when it was added.
struct Object {
    ObjectId id;
    std::string name;
    core::LayerId layer;
    Shape shape;
    core::Mesh mesh;
};

/// Why an edit of the model's objects was rejected.
enum class ModelError : std::uint8_t {
    NoSuchObject,  ///< No object has the id.
    LayerLocked,   ///< The edit would change an object on a locked layer, or put one there.
};

/// What the viewport draws of one object: its mesh, in its layer's colour.
/// The mesh is the model's, valid until the model next changes.
struct DisplayItem {
    ObjectId id;
    std::reference_wrapper<const core::Mesh> mesh;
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

    friend struct detail::ModelAccess;
};

}  // namespace lilivy::geometry
