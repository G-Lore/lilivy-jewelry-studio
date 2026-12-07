// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QSplitter>
#include <QString>

#include <array>
#include <optional>
#include <span>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/viewport.hpp"

namespace lilivy::ui {

/// The four standard views in a 2×2 grid, Top and Perspective above, Front
/// and Right below, with splitters between them. The two rows keep their
/// columns aligned. Double-clicking a view maximises it, hiding the other
/// three; double-clicking it again restores the grid.
class ViewportGrid final : public QSplitter {
    Q_OBJECT

public:
    ViewportGrid();
    ~ViewportGrid() override = default;

    ViewportGrid(const ViewportGrid&) = delete;
    ViewportGrid& operator=(const ViewportGrid&) = delete;
    ViewportGrid(ViewportGrid&&) = delete;
    ViewportGrid& operator=(ViewportGrid&&) = delete;

    /// Gives every view `items` to draw (`Viewport::set_scene`).
    void set_scene(std::span<const SceneItem> items);

    /// Highlights `ids` in every view (`Viewport::set_highlighted`).
    void set_highlighted(std::span<const geometry::ObjectId> ids);

    /// Draws `lines` over the scene in every view (`Viewport::set_overlay`).
    void set_overlay(std::span<const core::Polyline> lines);

    /// Marks `point` with `text` in `view` (`Viewport::set_marker`), and
    /// takes the marker away from every other view.
    void set_marker(core::StandardView view, const std::optional<core::Point3>& point,
                    const QString& text);

    /// Takes the marker away from every view.
    void clear_marker();

    /// Fits every view to the scene (`Viewport::zoom_extents`).
    void zoom_extents();

    /// The view of `view`, a child of the grid.
    [[nodiscard]] Viewport& viewport(core::StandardView view) const;

    /// The view filling the grid, if one is maximised.
    [[nodiscard]] std::optional<core::StandardView> maximised() const noexcept {
        return maximised_;
    }

    /// Maximises `view`, or restores the grid if `view` is the one maximised.
    void toggle_maximised(core::StandardView view);

Q_SIGNALS:
    /// A click in any of the views (`Viewport::clicked`).
    void clicked(const lilivy::ui::PickRequest& request, Qt::KeyboardModifiers modifiers);

    /// The last click in a view was the first click of a double-click
    /// (`Viewport::click_withdrawn`).
    void click_withdrawn();

    /// The mouse moved over a view with no button held (`Viewport::hovered`).
    void hovered(const lilivy::ui::PickRequest& request);

    /// The mouse left a view (`Viewport::hover_left`).
    void hover_left();

private:
    // Children of the grid, which owns them (Qt parent ownership).
    QSplitter* top_row_;
    QSplitter* bottom_row_;
    std::array<Viewport*, 4> viewports_{};  // In StandardView order.

    std::optional<core::StandardView> maximised_;
};

}  // namespace lilivy::ui
