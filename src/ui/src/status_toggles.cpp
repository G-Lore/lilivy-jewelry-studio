// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/status_toggles.hpp"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QColor>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
#include <QSettings>
#include <QString>
#include <QStringView>
#include <QToolButton>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <utility>

#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/gumball.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/osnap.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// A chip's height, in pixels.
constexpr int kChipHeight = 22;
/// The current layer's swatch: its side, in pixels.
constexpr int kSwatchSide = 12;
/// Coordinates are written with this many decimals.
constexpr int kDecimals = 3;
/// How near a stored step must be to one of the four to be taken for it.
constexpr double kStepMatch = 1e-9;

/// The settings keys, and the step a first start uses.
constexpr QStringView kOsnapKey = u"osnap/enabled";
constexpr QStringView kGumballKey = u"gumball/enabled";
constexpr QStringView kGridSnapKey = u"grid/snap";
constexpr QStringView kGridStepKey = u"grid/step";
constexpr QStringView kOrthoKey = u"ortho/enabled";
constexpr core::GridStep kDefaultStep = core::GridStep::Half;

/// What names `step` in an object name, and what its chip says.
QString key_of(core::GridStep step) {
    switch (step) {
        case core::GridStep::Tenth:
            return u"0_1"_s;
        case core::GridStep::Quarter:
            return u"0_25"_s;
        case core::GridStep::Half:
            return u"0_5"_s;
        case core::GridStep::One:
            return u"1"_s;
    }
    std::unreachable();
}

QString text_of(core::GridStep step) {
    switch (step) {
        case core::GridStep::Tenth:
            return u"0.1"_s;
        case core::GridStep::Quarter:
            return u"0.25"_s;
        case core::GridStep::Half:
            return u"0.5"_s;
        case core::GridStep::One:
            return u"1.0"_s;
    }
    std::unreachable();
}

/// The step `length` millimetres is, if it is one of the four.
std::optional<core::GridStep> step_of_length(double length) {
    const auto index = std::ranges::find_if(
                           core::kGridSteps,
                           [length](core::GridStep step) {
                               return std::abs(core::grid_step_length(step) - length) < kStepMatch;
                           }) -
                       core::kGridSteps.begin();
    if (index == std::ssize(core::kGridSteps)) {
        return std::nullopt;
    }
    return core::kGridSteps.at(static_cast<std::size_t>(index));
}

/// A text chip named `name`, saying `text`, checked as `checked`.
QToolButton& add_chip(QWidget& parent, QHBoxLayout& row, const QString& name, const QString& text,
                      bool checked) {
    auto& chip = make_child<QToolButton>(parent);
    chip.setObjectName(name);
    chip.setText(text);
    chip.setCheckable(true);
    chip.setChecked(checked);
    chip.setFixedHeight(kChipHeight);
    chip.setFocusPolicy(Qt::NoFocus);
    // Its look is the theme's (`theme_stylesheet`).
    chip.setProperty("chip", true);
    row.addWidget(&chip);
    return chip;
}

}  // namespace

StatusToggles::StatusToggles(DocumentController& document, CommandPanel& commands, OsnapBar& osnap,
                             Gumball& gumball)
    : document_{&document},
      commands_{&commands},
      coordinates_{&make_child<QLabel>(*this)},
      layer_swatch_{&make_child<QLabel>(*this)},
      layer_name_{&make_child<QLabel>(*this)} {
    auto& row = make_child<QHBoxLayout>(*this);
    setLayout(&row);
    row.setContentsMargins(0, 0, 0, 0);
    const QSettings settings;

    const bool osnap_on = settings.value(kOsnapKey, true).toBool();
    QToolButton& osnap_chip = add_chip(*this, row, u"status_osnap"_s, tr("Osnap"), osnap_on);
    osnap_chip.setToolTip(tr("Snap clicked points to objects, of the kinds in the Command dock"));
    osnap.set_enabled(osnap_on);
    connect(&osnap_chip, &QToolButton::toggled, &osnap, [&osnap](bool on) {
        osnap.set_enabled(on);
        QSettings{}.setValue(kOsnapKey, on);
    });

    const bool gumball_on = settings.value(kGumballKey, true).toBool();
    QToolButton& gumball_chip =
        add_chip(*this, row, u"status_gumball"_s, tr("Gumball"), gumball_on);
    gumball_chip.setToolTip(tr("Show the gumball on the selection"));
    gumball.set_enabled(gumball_on);
    connect(&gumball_chip, &QToolButton::toggled, &gumball, [&gumball](bool on) {
        gumball.set_enabled(on);
        QSettings{}.setValue(kGumballKey, on);
    });

    grid_snap_ = &add_chip(*this, row, u"status_grid_snap"_s, tr("Grid Snap"),
                           settings.value(kGridSnapKey, false).toBool());
    grid_snap_->setToolTip(tr("Round a point clicked on the construction plane to the step"));
    const core::GridStep stored =
        step_of_length(
            settings.value(kGridStepKey, core::grid_step_length(kDefaultStep)).toDouble())
            .value_or(kDefaultStep);
    auto& group = make_child<QButtonGroup>(*this);
    group.setExclusive(true);
    for (std::size_t index = 0; index < core::kGridSteps.size(); ++index) {
        const core::GridStep step = core::kGridSteps.at(index);
        QToolButton& chip =
            add_chip(*this, row, u"status_step_"_s + key_of(step), text_of(step), step == stored);
        chip.setToolTip(tr("Grid step: %1 mm").arg(text_of(step)));
        group.addButton(&chip);
        steps_.at(index) = &chip;
    }
    connect(grid_snap_, &QToolButton::toggled, this, [this](bool on) {
        QSettings{}.setValue(kGridSnapKey, on);
        apply_grid_snap();
    });
    connect(&group, &QButtonGroup::buttonToggled, this,
            [this](const QAbstractButton* button, bool checked) {
                if (const auto step = step_of(button); checked && step) {
                    QSettings{}.setValue(kGridStepKey, core::grid_step_length(*step));
                    apply_grid_snap();
                }
            });
    apply_grid_snap();

    const bool ortho_on = settings.value(kOrthoKey, false).toBool();
    QToolButton& ortho_chip = add_chip(*this, row, u"status_ortho"_s, tr("Ortho"), ortho_on);
    ortho_chip.setToolTip(tr("Keep a clicked point square to the plane's axes from the last one"));
    commands.set_ortho(ortho_on);
    connect(&ortho_chip, &QToolButton::toggled, &commands, [&commands](bool on) {
        commands.set_ortho(on);
        QSettings{}.setValue(kOrthoKey, on);
    });

    coordinates_->setObjectName(u"status_coordinates"_s);
    coordinates_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    coordinates_->setFixedWidth(kCoordinatesWidth);
    coordinates_->setTextFormat(Qt::PlainText);
    row.addWidget(coordinates_);
    connect(&commands, &CommandPanel::pointed, this, &StatusToggles::show_coordinates);

    layer_swatch_->setObjectName(u"status_layer_swatch"_s);
    layer_swatch_->setFixedSize(kSwatchSide, kSwatchSide);
    layer_name_->setObjectName(u"status_layer"_s);
    layer_name_->setTextFormat(Qt::PlainText);
    layer_name_->setMaximumWidth(kLayerNameWidth);
    row.addWidget(layer_swatch_);
    row.addWidget(layer_name_);
    connect(document_, &DocumentController::changed, this, &StatusToggles::show_layer);
    show_layer();
}

std::optional<core::GridStep> StatusToggles::step_of(const QAbstractButton* button) const {
    for (std::size_t index = 0; index < steps_.size(); ++index) {
        if (steps_.at(index) == button) {
            return core::kGridSteps.at(index);
        }
    }
    return std::nullopt;
}

void StatusToggles::apply_grid_snap() {
    const bool on = grid_snap_->isChecked();
    std::optional<core::GridStep> step;
    for (QToolButton* chip : steps_) {
        chip->setEnabled(on);
        if (on && chip->isChecked()) {
            step = step_of(chip);
        }
    }
    commands_->set_grid_snap(step);
}

void StatusToggles::show_coordinates(const std::optional<core::Point3>& point) {
    if (!point) {
        coordinates_->clear();
        return;
    }
    coordinates_->setText(u"x %1 y %2 z %3"_s.arg(point->x, 0, 'f', kDecimals)
                              .arg(point->y, 0, 'f', kDecimals)
                              .arg(point->z, 0, 'f', kDecimals));
}

void StatusToggles::show_layer() {
    const core::LayerTable& layers = document_->document().layers();
    const auto current = layers.layer(layers.current());
    if (!current) {
        return;  // The table's current layer always exists.
    }
    const core::Layer& layer = current->get();
    QPixmap swatch(kSwatchSide, kSwatchSide);
    swatch.fill(QColor(layer.colour.red, layer.colour.green, layer.colour.blue));
    layer_swatch_->setPixmap(swatch);
    const QString name = QString::fromStdString(layer.name);
    layer_name_->setText(
        QFontMetrics(layer_name_->font()).elidedText(name, Qt::ElideRight, kLayerNameWidth));
    layer_name_->setToolTip(tr("Current layer: %1").arg(name));
}

}  // namespace lilivy::ui
