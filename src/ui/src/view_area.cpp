// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/view_area.hpp"

#include <QSignalBlocker>
#include <QTabBar>
#include <QVBoxLayout>
#include <QWidget>

#include <array>
#include <cstddef>
#include <optional>

#include "lilivy/core/camera.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"

namespace lilivy::ui {
namespace {

using core::StandardView;
using namespace Qt::StringLiterals;

/// What each tab stands for, in the tab bar's order: Four Views first.
constexpr std::array<std::optional<StandardView>, 5> kLayouts{
    std::nullopt, StandardView::Perspective, StandardView::Top, StandardView::Front,
    StandardView::Right};

}  // namespace

ViewArea::ViewArea() : grid_{&make_child<ViewportGrid>(*this)}, tabs_{&make_child<QTabBar>(*this)} {
    tabs_->setObjectName(u"view_tabs"_s);
    tabs_->setDrawBase(false);
    tabs_->setExpanding(false);
    for (const std::optional<StandardView>& layout : kLayouts) {
        tabs_->addTab(layout ? view_title(*layout) : tr("Four Views"));
    }

    // Installed at once: a layout not yet on its widget takes the widget
    // for a parent layout.
    auto& layout = make_child<QVBoxLayout>(*this);
    setLayout(&layout);
    layout.setContentsMargins(0, 0, 0, 0);
    layout.setSpacing(0);
    layout.addWidget(grid_, 1);
    layout.addWidget(tabs_);

    connect(tabs_, &QTabBar::currentChanged, this,
            [this](int index) { grid_->set_maximised(layout_of(index)); });
    connect(grid_, &ViewportGrid::maximised_changed, this, &ViewArea::follow_grid);
}

std::optional<StandardView> ViewArea::layout_of(int index) noexcept {
    if (index < 0 || static_cast<std::size_t>(index) >= kLayouts.size()) {
        return std::nullopt;
    }
    return kLayouts.at(static_cast<std::size_t>(index));
}

int ViewArea::tab_of(std::optional<StandardView> layout) noexcept {
    for (std::size_t index = 0; index < kLayouts.size(); ++index) {
        if (kLayouts.at(index) == layout) {
            return static_cast<int>(index);
        }
    }
    return 0;
}

void ViewArea::follow_grid() {
    // The grid has its layout already: the tab bar only shows it.
    const QSignalBlocker quiet(tabs_);
    tabs_->setCurrentIndex(tab_of(grid_->maximised()));
}

}  // namespace lilivy::ui
