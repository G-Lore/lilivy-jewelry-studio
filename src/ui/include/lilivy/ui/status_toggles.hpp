// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

#include <array>
#include <optional>

#include "lilivy/core/snap.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/gumball.hpp"
#include "lilivy/ui/osnap.hpp"

class QAbstractButton;
class QLabel;
class QToolButton;

namespace lilivy::ui {

/// The status bar's permanent widgets, left to right: text chips (checkable
/// `QToolButton`s with the `chip` property) that switch the modeling aids,
/// then where the cursor is, then the current layer.
///
/// - **Osnap** (`status_osnap`): the master switch of the object snaps
///   (`OsnapBar::set_enabled`); off, no click snaps to an object, and the
///   kinds stay as they were for when it is on again.
/// - **Gumball** (`status_gumball`): whether the gumball is shown
///   (`Gumball::set_enabled`).
/// - **Grid Snap** (`status_grid_snap`) and four exclusive step chips,
///   `status_step_0_1`, `status_step_0_25`, `status_step_0_5` and
///   `status_step_1`, enabled while it is on: the step a click on a
///   construction plane rounds to (`CommandPanel::set_grid_snap`).
/// - **Ortho** (`status_ortho`): a clicked point kept square to the plane's
///   axes from the waiting command's last point (`CommandPanel::set_ortho`).
/// - The coordinates (`status_coordinates`, `x 12.500 y 3.000 z 0.000` in a
///   fixed font): the point a click where the cursor is would give
///   (`CommandPanel::pointed`), refreshed when an aid changes, blank while
///   the cursor is over no view or
///   the point is nowhere.
/// - The current layer (`status_layer_swatch`, `status_layer`): its colour
///   and its name, elided past `kLayerNameWidth` pixels, refreshed at every
///   change to the document.
///
/// Each switch is kept with `QSettings` (`osnap/enabled` and
/// `gumball/enabled`, on at first; `grid/snap` and `ortho/enabled`, off;
/// `grid/step`, 0.5 mm), read when the widget is made, which applies it to
/// what it switches, and written at every toggle.
///
/// The widget refers to what it switches, which must outlive it.
class StatusToggles final : public QWidget {
    Q_OBJECT

public:
    /// The coordinates' width, and the layer name's before it is elided,
    /// in pixels.
    static constexpr int kCoordinatesWidth = 190;
    static constexpr int kLayerNameWidth = 140;

    StatusToggles(DocumentController& document, CommandPanel& commands, OsnapBar& osnap,
                  Gumball& gumball);

private:
    /// The step its chip names, if `button` is a step chip.
    [[nodiscard]] std::optional<core::GridStep> step_of(const QAbstractButton* button) const;
    /// Hands the panel the grid step the chips say, or none while Grid Snap
    /// is off, and enables the step chips with it.
    void apply_grid_snap();
    void show_coordinates(const std::optional<core::Point3>& point);
    void show_layer();

    DocumentController* document_;  // Not owned; outlive the widget.
    CommandPanel* commands_;
    // Children of the widget, which owns them.
    QToolButton* grid_snap_ = nullptr;
    std::array<QToolButton*, core::kGridSteps.size()> steps_{};
    QLabel* coordinates_;
    QLabel* layer_swatch_;
    QLabel* layer_name_;
};

}  // namespace lilivy::ui
