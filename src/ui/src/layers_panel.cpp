// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/layers_panel.hpp"

#include <QAbstractItemView>
#include <QColor>
#include <QColorDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QModelIndex>
#include <QPushButton>
#include <QString>
#include <QTableView>
#include <QVBoxLayout>
#include <QVariant>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/make_child.hpp"

namespace lilivy::ui {
namespace {

using core::LayerId;
using geometry::Edit;
using namespace Qt::StringLiterals;

// The colours new layers take in turn: distinct from each other and from
// the Default layer's gold, and readable against the viewport background.
constexpr std::array kNewLayerColours{
    core::Rgb{.red = 192, .green = 192, .blue = 200},  // white metal
    core::Rgb{.red = 200, .green = 40, .blue = 60},    // ruby
    core::Rgb{.red = 40, .green = 90, .blue = 200},    // sapphire
    core::Rgb{.red = 30, .green = 150, .blue = 80},    // emerald
    core::Rgb{.red = 183, .green = 110, .blue = 121},  // rose gold
    core::Rgb{.red = 140, .green = 80, .blue = 170},   // amethyst
};

QColor to_qcolor(core::Rgb colour) { return {colour.red, colour.green, colour.blue}; }

core::Rgb to_rgb(const QColor& colour) {
    const QColor rgb = colour.toRgb();
    return {.red = static_cast<std::uint8_t>(rgb.red()),
            .green = static_cast<std::uint8_t>(rgb.green()),
            .blue = static_cast<std::uint8_t>(rgb.blue())};
}

Qt::CheckState check_state(bool checked) { return checked ? Qt::Checked : Qt::Unchecked; }

/// The document's layer ids, in display order.
std::vector<LayerId> layer_ids(const DocumentController& document) {
    std::vector<LayerId> ids;
    std::ranges::transform(document.document().layers().layers(), std::back_inserter(ids),
                           &core::Layer::id);
    return ids;
}

}  // namespace

// --- LayerListModel --------------------------------------------------------

LayerListModel::LayerListModel(DocumentController& document)
    : document_{&document}, ids_{layer_ids(document)} {
    connect(document_, &DocumentController::changed, this, &LayerListModel::document_changed);
}

int LayerListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(ids_.size());
}

int LayerListModel::columnCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : kColumns;
}

QVariant LayerListModel::data(const QModelIndex& index, int role) const {
    const auto id = layer_at(index.row());
    if (!index.isValid() || !id) {
        return {};
    }
    const auto& layers = document_->document().layers();
    const auto found = layers.layer(*id);
    if (!found) {
        return {};
    }
    const core::Layer& layer = found->get();
    switch (index.column()) {
        case kCurrent:
            if (role == Qt::DisplayRole) {
                return layer.id == layers.current() ? u"●"_s : QString{};
            }
            if (role == Qt::ToolTipRole) {
                return LayersPanel::tr("Current layer: new objects go here");
            }
            if (role == Qt::TextAlignmentRole) {
                return QVariant::fromValue(Qt::Alignment{Qt::AlignCenter});
            }
            return {};
        case kName:
            if (role == Qt::DisplayRole || role == Qt::EditRole) {
                return QString::fromStdString(layer.name);
            }
            return {};
        case kColour:
            if (role == Qt::DecorationRole) {
                return to_qcolor(layer.colour);
            }
            if (role == Qt::ToolTipRole) {
                return to_qcolor(layer.colour).name();
            }
            return {};
        case kVisible:
            return role == Qt::CheckStateRole ? QVariant{check_state(layer.visible)} : QVariant{};
        case kLocked:
            return role == Qt::CheckStateRole ? QVariant{check_state(layer.locked)} : QVariant{};
        default:
            return {};
    }
}

QVariant LayerListModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
        case kCurrent:
            return QString{};
        case kName:
            return LayersPanel::tr("Name");
        case kColour:
            return LayersPanel::tr("Colour");
        case kVisible:
            return LayersPanel::tr("Visible");
        case kLocked:
            return LayersPanel::tr("Locked");
        default:
            return {};
    }
}

Qt::ItemFlags LayerListModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    const Qt::ItemFlags base = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    switch (index.column()) {
        case kName:
            return base | Qt::ItemIsEditable;
        case kVisible:
        case kLocked:
            return base | Qt::ItemIsUserCheckable;
        default:
            return base;
    }
}

bool LayerListModel::setData(const QModelIndex& index, const QVariant& value, int role) {
    const auto id = layer_at(index.row());
    if (!index.isValid() || !id) {
        return false;
    }
    const auto found = document_->document().layers().layer(*id);
    if (!found) {
        return false;
    }
    const core::Layer& layer = found->get();
    // An edit that changes nothing is not pushed: it would only be an undo
    // step that does nothing.
    if (index.column() == kName && role == Qt::EditRole) {
        std::string name = value.toString().toStdString();
        return name == layer.name || document_->push(Edit::rename_layer(*id, std::move(name)));
    }
    if (role == Qt::CheckStateRole && (index.column() == kVisible || index.column() == kLocked)) {
        const bool checked = value.value<Qt::CheckState>() == Qt::Checked;
        if (index.column() == kVisible) {
            return checked == layer.visible ||
                   document_->push(Edit::set_layer_visible(*id, checked));
        }
        return checked == layer.locked || document_->push(Edit::set_layer_locked(*id, checked));
    }
    return false;
}

std::optional<LayerId> LayerListModel::layer_at(int row) const noexcept {
    if (row < 0 || static_cast<std::size_t>(row) >= ids_.size()) {
        return std::nullopt;
    }
    return ids_[static_cast<std::size_t>(row)];
}

std::optional<int> LayerListModel::row_of(LayerId layer) const noexcept {
    const auto found = std::ranges::find(ids_, layer);
    if (found == ids_.end()) {
        return std::nullopt;
    }
    return static_cast<int>(std::distance(ids_.begin(), found));
}

void LayerListModel::document_changed() {
    // Until the reset below, ids_ is still what the views show, so a view
    // (and the panel, keeping its selection) reads its rows as they were.
    std::vector<LayerId> ids = layer_ids(*document_);
    if (ids != ids_) {
        // A layer came or went: the rows no longer match, and the views
        // start over (the panel keeps the selected layer across it).
        beginResetModel();
        ids_ = std::move(ids);
        endResetModel();
    } else if (!ids_.empty()) {
        const auto rows = static_cast<int>(ids_.size());
        // The same layers, maybe edited: views keep their selection and any
        // editor open, which a reset would close.
        Q_EMIT dataChanged(index(0, 0), index(rows - 1, kColumns - 1));
    }
}

// --- LayersPanel -----------------------------------------------------------

LayersPanel::LayersPanel(DocumentController& document)
    : document_{&document},
      model_{&make_child<LayerListModel>(*this, document)},
      table_{&make_child<QTableView>(*this)} {
    table_->setObjectName(u"layer_table"_s);
    table_->setModel(model_);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    table_->verticalHeader()->hide();
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(LayerListModel::kName, QHeaderView::Stretch);

    auto& buttons = make_child<QWidget>(*this);
    auto& add = make_child<QPushButton>(buttons, tr("Add"));
    add.setObjectName(u"add_layer"_s);
    add.setToolTip(tr("Add a layer"));
    auto& remove = make_child<QPushButton>(buttons, tr("Remove"));
    remove.setObjectName(u"remove_layer"_s);
    remove.setToolTip(tr("Remove the selected layer"));
    auto& current = make_child<QPushButton>(buttons, tr("Make current"));
    current.setObjectName(u"make_current"_s);
    current.setToolTip(tr("Put new objects on the selected layer"));

    auto& row = make_child<QHBoxLayout>(buttons);
    buttons.setLayout(&row);
    row.setContentsMargins(0, 0, 0, 0);
    row.addWidget(&add);
    row.addWidget(&remove);
    row.addWidget(&current);
    row.addStretch();

    auto& column = make_child<QVBoxLayout>(*this);
    setLayout(&column);
    column.addWidget(&buttons);
    column.addWidget(table_);

    connect(&add, &QPushButton::clicked, this, &LayersPanel::add_layer);
    connect(&remove, &QPushButton::clicked, this, &LayersPanel::remove_layer);
    connect(&current, &QPushButton::clicked, this, &LayersPanel::make_current);
    connect(table_, &QTableView::doubleClicked, this, &LayersPanel::activated);

    // A reset empties the selection: put back the layer that was selected.
    connect(model_, &QAbstractItemModel::modelAboutToBeReset, this,
            [this] { kept_selection_ = selected(); });
    connect(model_, &QAbstractItemModel::modelReset, this, [this] {
        if (const auto row_index =
                kept_selection_ ? model_->row_of(*kept_selection_) : std::nullopt) {
            table_->selectRow(*row_index);
        }
    });
}

std::optional<LayerId> LayersPanel::selected() const {
    const QModelIndexList rows = table_->selectionModel()->selectedRows();
    if (rows.isEmpty()) {
        return std::nullopt;
    }
    return model_->layer_at(rows.front().row());
}

void LayersPanel::add_layer() {
    const auto& layers = document_->document().layers();
    // "Layer N" for the first N no layer is named.
    std::string name;
    for (std::size_t number = 1;; ++number) {
        name = tr("Layer %1").arg(number).toStdString();
        if (!std::ranges::contains(layers.layers(), name, &core::Layer::name)) {
            break;
        }
    }
    const core::Rgb colour =
        kNewLayerColours.at((layers.layers().size() - 1) % kNewLayerColours.size());
    if (document_->push(Edit::add_layer(std::move(name), colour))) {
        table_->selectRow(model_->rowCount({}) - 1);
    }
}

void LayersPanel::remove_layer() {
    if (const auto layer = selected()) {
        document_->push(Edit::remove_layer(*layer));
    }
}

void LayersPanel::make_current() {
    if (const auto layer = selected()) {
        if (*layer != document_->document().layers().current()) {
            document_->push(Edit::set_current_layer(*layer));
        }
    }
}

void LayersPanel::activated(const QModelIndex& index) {
    const auto layer = model_->layer_at(index.row());
    if (!layer) {
        return;
    }
    if (index.column() == LayerListModel::kCurrent) {
        if (*layer != document_->document().layers().current()) {
            document_->push(Edit::set_current_layer(*layer));
        }
    } else if (index.column() == LayerListModel::kColour) {
        const core::Rgb old = document_->document().layers().layer(*layer)->get().colour;
        const QColor chosen = QColorDialog::getColor(to_qcolor(old), this, tr("Layer colour"));
        if (chosen.isValid() && to_rgb(chosen) != old) {
            document_->push(Edit::set_layer_colour(*layer, to_rgb(chosen)));
        }
    }
}

}  // namespace lilivy::ui
