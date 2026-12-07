// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <Qt>

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/geometry/model.hpp"

namespace lilivy::ui {

/// The objects the user has picked, in the order they were picked: the input
/// of every command that takes objects (ARCHITECTURE.md). Each id is held
/// once. Not part of the document, and not undoable.
///
/// The mutators return whether the selection changed, so that its owner
/// tells the widgets only when it did.
class Selection final {
public:
    /// Adds `id` at the end, unless it is already held.
    bool add(geometry::ObjectId id);
    bool remove(geometry::ObjectId id);
    bool clear() noexcept;

    /// Keeps only the ids `keep` accepts, in their order.
    template <std::predicate<geometry::ObjectId> Keep>
    bool retain(Keep keep) {
        const std::size_t before = ids_.size();
        std::erase_if(ids_, [&](geometry::ObjectId id) {
            if (keep(id)) {
                return false;
            }
            members_.erase(id);
            return true;
        });
        return ids_.size() != before;
    }

    [[nodiscard]] bool contains(geometry::ObjectId id) const noexcept;
    [[nodiscard]] bool empty() const noexcept { return ids_.empty(); }
    /// The ids, in pick order.
    [[nodiscard]] std::span<const geometry::ObjectId> ids() const noexcept { return ids_; }

private:
    std::vector<geometry::ObjectId> ids_;  // Pick order.
    std::set<geometry::ObjectId> members_;
};

/// What a click does to the selection.
enum class SelectMode : std::uint8_t {
    Replace,  ///< The object picked becomes the whole selection; nothing picked clears it.
    Add,      ///< The object picked is added; nothing picked changes nothing.
    Remove,   ///< The object picked is removed; nothing picked changes nothing.
};

/// The mode of a click with `modifiers` held: Ctrl removes, else Shift adds,
/// else the click replaces.
[[nodiscard]] SelectMode select_mode(Qt::KeyboardModifiers modifiers) noexcept;

/// A click in a view, in the terms picking needs: the ray it looks along,
/// and where it is on the screen of a view of that size, with the view's
/// world-to-clip matrix, for measuring the distance to edges; and which
/// view it is, whose construction plane a point picked there lies on.
struct PickRequest {
    core::StandardView view = core::StandardView::Top;
    core::Ray ray{};
    core::Mat4 view_projection{};
    float width = 0.0F;
    float height = 0.0F;
    float x = 0.0F;  ///< Pixels from the view's left edge.
    float y = 0.0F;  ///< Pixels from the view's top edge.
};

/// How near a click must come to an edge, in pixels, to pick its object.
inline constexpr float kPickTolerance = 6.0F;

/// Whether `object` can be picked or selected: whether its layer is visible
/// and unlocked.
[[nodiscard]] bool selectable(const geometry::Object& object,
                              const core::LayerTable& layers) noexcept;

/// The object a click picks: the one of `model` whose faces the ray meets
/// nearest, of those on visible layers, if it is selectable (a locked
/// object is drawn, and hides what is behind it); if the ray meets no face,
/// the selectable object with an edge nearest the click on the screen,
/// within `tolerance` pixels; else none.
[[nodiscard]] std::optional<geometry::ObjectId> pick(const geometry::Model& model,
                                                     const core::LayerTable& layers,
                                                     const PickRequest& request,
                                                     float tolerance = kPickTolerance) noexcept;

}  // namespace lilivy::ui
