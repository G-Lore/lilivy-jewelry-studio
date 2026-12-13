// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/viewport_grid.hpp"

#include <QAction>
#include <QSplitter>
#include <QString>

#include <array>
#include <cstddef>
#include <optional>
#include <span>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/viewport.hpp"

namespace lilivy::ui {
namespace {

using core::StandardView;

// Named, not temporaries, for make_child (its header says why).
constexpr Qt::Orientation kHorizontal = Qt::Horizontal;
constexpr StandardView kTop = StandardView::Top;
constexpr StandardView kFront = StandardView::Front;
constexpr StandardView kRight = StandardView::Right;
constexpr StandardView kPerspective = StandardView::Perspective;

constexpr std::array kViews{kTop, kFront, kRight, kPerspective};

std::size_t index_of(StandardView view) noexcept { return static_cast<std::size_t>(view); }

}  // namespace

ViewportGrid::ViewportGrid()
    : QSplitter(Qt::Vertical),
      top_row_{&make_child<QSplitter>(*this, kHorizontal)},
      bottom_row_{&make_child<QSplitter>(*this, kHorizontal)} {
    viewports_.at(index_of(kTop)) = &make_child<Viewport>(*top_row_, kTop);
    viewports_.at(index_of(kPerspective)) = &make_child<Viewport>(*top_row_, kPerspective);
    viewports_.at(index_of(kFront)) = &make_child<Viewport>(*bottom_row_, kFront);
    viewports_.at(index_of(kRight)) = &make_child<Viewport>(*bottom_row_, kRight);

    // Each row from left to right, the top row first.
    top_row_->addWidget(&viewport(kTop));
    top_row_->addWidget(&viewport(kPerspective));
    bottom_row_->addWidget(&viewport(kFront));
    bottom_row_->addWidget(&viewport(kRight));
    addWidget(top_row_);
    addWidget(bottom_row_);
    for (QSplitter* splitter : std::array<QSplitter*, 3>{this, top_row_, bottom_row_}) {
        splitter->setChildrenCollapsible(false);
        splitter->setStretchFactor(0, 1);
        splitter->setStretchFactor(1, 1);
    }

    // setSizes does not emit splitterMoved, so the two do not chase each other.
    connect(top_row_, &QSplitter::splitterMoved, this,
            [this] { bottom_row_->setSizes(top_row_->sizes()); });
    connect(bottom_row_, &QSplitter::splitterMoved, this,
            [this] { top_row_->setSizes(bottom_row_->sizes()); });

    for (const StandardView view : kViews) {
        connect(&viewport(view), &Viewport::double_clicked, this,
                [this, view] { toggle_maximised(view); });
        connect(&viewport(view), &Viewport::maximise_toggled, this, [this, view](bool maximised) {
            set_maximised(maximised ? std::optional{view} : std::nullopt);
        });
        connect(&viewport(view), &Viewport::clicked, this, &ViewportGrid::clicked);
        connect(&viewport(view), &Viewport::click_withdrawn, this, &ViewportGrid::click_withdrawn);
        connect(&viewport(view), &Viewport::hovered, this, &ViewportGrid::hovered);
        connect(&viewport(view), &Viewport::hover_left, this, &ViewportGrid::hover_left);
        connect(&viewport(view), &Viewport::gumball_pressed, this, &ViewportGrid::gumball_pressed);
        connect(&viewport(view), &Viewport::gumball_dragged, this, &ViewportGrid::gumball_dragged);
        connect(&viewport(view), &Viewport::gumball_released, this,
                &ViewportGrid::gumball_released);
    }
}

void ViewportGrid::set_highlighted(std::span<const geometry::ObjectId> ids) {
    for (Viewport* view : viewports_) {
        view->set_highlighted(ids);
    }
}

void ViewportGrid::set_overlay(std::span<const core::Polyline> lines) {
    for (Viewport* view : viewports_) {
        view->set_overlay(lines);
    }
}

void ViewportGrid::set_clicks_only(bool on) {
    for (Viewport* view : viewports_) {
        view->set_clicks_only(on);
    }
}

void ViewportGrid::set_marker(StandardView view, const std::optional<core::Point3>& point,
                              const QString& text) {
    for (Viewport* each : viewports_) {
        each->set_marker(each->view() == view ? point : std::nullopt, text);
    }
}

void ViewportGrid::set_gumball(const std::optional<core::Point3>& centre) {
    for (Viewport* view : viewports_) {
        view->set_gumball(centre);
    }
}

void ViewportGrid::end_gumball_drag() noexcept {
    for (Viewport* view : viewports_) {
        view->end_gumball_drag();
    }
}

void ViewportGrid::set_preview(std::span<const geometry::ObjectId> ids,
                               const core::Mat4& placement) {
    for (Viewport* view : viewports_) {
        view->set_preview(ids, placement);
    }
}

void ViewportGrid::clear_preview() {
    for (Viewport* view : viewports_) {
        view->clear_preview();
    }
}

void ViewportGrid::clear_marker() {
    for (Viewport* each : viewports_) {
        each->set_marker(std::nullopt, {});
    }
}

void ViewportGrid::set_scene(std::span<const SceneItem> items) {
    for (Viewport* view : viewports_) {
        view->set_scene(items);
    }
}

void ViewportGrid::zoom_extents() {
    for (Viewport* view : viewports_) {
        view->zoom_extents();
    }
}

Viewport& ViewportGrid::viewport(StandardView view) const { return *viewports_.at(index_of(view)); }

void ViewportGrid::set_maximised(std::optional<StandardView> view) {
    if (maximised_ == view) {
        return;
    }
    if (!view) {
        for (Viewport* other : viewports_) {
            other->show();
        }
        top_row_->show();
        bottom_row_->show();
    } else {
        for (Viewport* other : viewports_) {
            other->setVisible(other->view() == *view);
        }
        const QWidget* row = viewport(*view).parentWidget();
        top_row_->setVisible(row == top_row_);
        bottom_row_->setVisible(row == bottom_row_);
    }
    maximised_ = view;
    for (Viewport* each : viewports_) {
        each->show_maximised(each->view() == view);
    }
    Q_EMIT this->maximised_changed();
}

void ViewportGrid::set_construction_grid(bool shown) {
    for (Viewport* view : viewports_) {
        view->set_construction_grid(shown);
    }
}

void ViewportGrid::add_title_action(QAction& action) {
    for (Viewport* view : viewports_) {
        view->add_title_action(action);
    }
}

void ViewportGrid::toggle_maximised(StandardView view) {
    set_maximised(maximised_ == view ? std::nullopt : std::optional{view});
}

}  // namespace lilivy::ui
