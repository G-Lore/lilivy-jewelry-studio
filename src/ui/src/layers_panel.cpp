// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/layers_panel.hpp"

#include <QAbstractItemView>
#include <QColor>
#include <QColorDialog>
#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QModelIndex>
#include <QMouseEvent>
#include <QSize>
#include <QString>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>
#include <QWidget>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/layer_colours.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/theme.hpp"

namespace lilivy::ui {
namespace {

using core::LayerId;
using geometry::Edit;
using namespace Qt::StringLiterals;

QColor to_qcolor(core::Rgb colour) { return {colour.red, colour.green, colour.blue}; }

core::Rgb to_rgb(const QColor& colour) {
    const QColor rgb = colour.toRgb();
    return {.red = static_cast<std::uint8_t>(rgb.red()),
            .green = static_cast<std::uint8_t>(rgb.green()),
            .blue = static_cast<std::uint8_t>(rgb.blue())};
}

Qt::CheckState check_state(bool checked) { return checked ? Qt::Checked : Qt::Unchecked; }

/// The delegate of the icon columns: it draws the cell's icon (a tick, an
/// eye, a padlock) centred, and without the check box a check state would
/// bring. In a checkable cell it toggles that state on a click anywhere in
/// the cell or on Space, where a check box would take only a click on
/// itself.
class ToggleDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option,
                     const QModelIndex& index) override {
        if (!index.flags().testFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled)) {
            return false;
        }
        bool toggles = false;
        switch (event->type()) {
            case QEvent::MouseButtonRelease:
                if (const auto* mouse = dynamic_cast<const QMouseEvent*>(event)) {
                    toggles = mouse->button() == Qt::LeftButton &&
                              option.rect.contains(mouse->position().toPoint());
                }
                break;
            case QEvent::MouseButtonDblClick:
                return true;  // Its release toggles, as a check box's does.
            case QEvent::KeyPress:
                if (const auto* key = dynamic_cast<const QKeyEvent*>(event)) {
                    toggles = key->key() == Qt::Key_Space || key->key() == Qt::Key_Select;
                }
                break;
            default:
                break;
        }
        if (!toggles) {
            return false;
        }
        const bool checked = index.data(Qt::CheckStateRole).value<Qt::CheckState>() == Qt::Checked;
        model->setData(index, check_state(!checked), Qt::CheckStateRole);
        return true;
    }

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        option->features.setFlag(QStyleOptionViewItem::HasCheckIndicator, false);
        option->decorationAlignment = Qt::AlignCenter;
        option->decorationPosition = QStyleOptionViewItem::Top;
    }
};

/// The document's layer ids, in display order.
std::vector<LayerId> layer_ids(const DocumentController& document) {
    std::vector<LayerId> ids;
    std::ranges::transform(document.document().layers().layers(), std::back_inserter(ids),
                           &core::Layer::id);
    return ids;
}

}  // namespace

// --- LayerListModel --------------------------------------------------------

LayerListModel::LayerListModel(DocumentController& document, const IconSet& icons)
    : document_{&document}, icons_{&icons}, ids_{layer_ids(document)} {
    // Another document's layers may have the ids of the old one's: the
    // views start over, and a name being edited is let go of, rather than
    // given to the new document's layer of the same id.
    connect(document_, &DocumentController::document_replaced, this, [this] {
        beginResetModel();
        ids_ = layer_ids(*document_);
        endResetModel();
    });
    connect(document_, &DocumentController::changed, this, &LayerListModel::document_changed);
}

int LayerListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(ids_.size());
}

int LayerListModel::columnCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : kColumns;
}

namespace {

/// A toggle column's cell: its check state, the icon for that state, and a
/// tooltip that says what a click does.
struct Toggle {
    bool on;
    QIcon on_icon;
    QIcon off_icon;
    QString on_tip;
    QString off_tip;
};

QVariant toggle_data(const Toggle& toggle, int role) {
    switch (role) {
        case Qt::CheckStateRole:
            return check_state(toggle.on);
        case Qt::DecorationRole:
            return toggle.on ? toggle.on_icon : toggle.off_icon;
        case Qt::ToolTipRole:
            return toggle.on ? toggle.on_tip : toggle.off_tip;
        default:
            return {};
    }
}

QVariant current_data(bool current, const IconSet& icons, int role) {
    switch (role) {
        case Qt::DecorationRole:
            return current ? QVariant{icons.icon("layer-current")} : QVariant{};
        case Qt::ToolTipRole:
            return current ? LayersPanel::tr("Current layer: new objects go here")
                           : LayersPanel::tr("Double-click to make this layer current");
        default:
            return {};
    }
}

QVariant name_data(const core::Layer& layer, int role) {
    if (role == Qt::DisplayRole || role == Qt::EditRole) {
        return QString::fromStdString(layer.name);
    }
    if (role == Qt::ForegroundRole && !layer.visible) {
        return qcolour(Token::TextTertiary);  // A hidden layer's name is dimmed.
    }
    return {};
}

QVariant colour_data(const core::Layer& layer, int role) {
    if (role == Qt::DecorationRole) {
        return to_qcolor(layer.colour);
    }
    if (role == Qt::ToolTipRole) {
        return to_qcolor(layer.colour).name();
    }
    return {};
}

}  // namespace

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
            return current_data(layer.id == layers.current(), *icons_, role);
        case kName:
            return name_data(layer, role);
        case kColour:
            return colour_data(layer, role);
        case kVisible:
            return toggle_data({.on = layer.visible,
                                .on_icon = icons_->icon("layer-visible"),
                                .off_icon = icons_->icon("layer-hidden"),
                                .on_tip = LayersPanel::tr("Shown: click to hide"),
                                .off_tip = LayersPanel::tr("Hidden: click to show")},
                               role);
        case kLocked:
            return toggle_data({.on = layer.locked,
                                .on_icon = icons_->icon("layer-locked"),
                                .off_icon = icons_->icon("layer-unlocked"),
                                .on_tip = LayersPanel::tr("Locked: click to unlock"),
                                .off_tip = LayersPanel::tr("Unlocked: click to lock")},
                               role);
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

LayersPanel::LayersPanel(DocumentController& document, const IconSet& icons)
    : document_{&document},
      model_{&make_child<LayerListModel>(*this, document, icons)},
      table_{&make_child<QTableView>(*this)} {
    table_->setObjectName(u"layer_table"_s);
    table_->setModel(model_);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    table_->verticalHeader()->hide();
    table_->setIconSize(QSize(kPanelIconSize, kPanelIconSize));
    // The current mark is centred as the toggles are, and toggles nothing.
    for (const int column :
         {LayerListModel::kCurrent, LayerListModel::kVisible, LayerListModel::kLocked}) {
        table_->setItemDelegateForColumn(column, &make_child<ToggleDelegate>(*table_));
    }
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(LayerListModel::kName, QHeaderView::Stretch);

    auto& buttons = make_child<QWidget>(*this);
    // An icon button: no text, its name in its tooltip and for screen readers.
    const auto icon_button = [&buttons, &icons](const QString& name, std::string_view icon,
                                                const QString& label) -> QToolButton& {
        auto& button = make_child<QToolButton>(buttons);
        button.setObjectName(name);
        button.setProperty("icon_button", true);
        button.setIcon(icons.icon(icon));
        button.setIconSize(QSize(kPanelIconSize, kPanelIconSize));
        button.setToolTip(label);
        button.setAccessibleName(label);
        return button;
    };
    auto& add = icon_button(u"add_layer"_s, "add", tr("Add a layer"));
    auto& remove = icon_button(u"remove_layer"_s, "remove", tr("Remove the selected layer"));
    auto& current = icon_button(u"make_current"_s, "layer-current",
                                tr("Make the selected layer current: new objects go there"));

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

    connect(&add, &QToolButton::clicked, this, &LayersPanel::add_layer);
    connect(&remove, &QToolButton::clicked, this, &LayersPanel::remove_layer);
    connect(&current, &QToolButton::clicked, this, &LayersPanel::make_current);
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
    // After the model's own reset (connected first, in its constructor),
    // which kept the old document's selected layer id: in another document
    // that id names another layer, which nobody chose.
    connect(document_, &DocumentController::document_replaced, table_,
            [this] { table_->clearSelection(); });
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
    if (document_->push(Edit::add_layer(std::move(name), new_layer_colour(layers)))) {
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
        if (document_->refuses_while_busy()) {
            return;  // Before the dialog: another design may open under it.
        }
        const core::Rgb old = document_->document().layers().layer(*layer)->get().colour;
        const QColor chosen = QColorDialog::getColor(to_qcolor(old), this, tr("Layer colour"));
        if (chosen.isValid() && to_rgb(chosen) != old) {
            document_->push(Edit::set_layer_colour(*layer, to_rgb(chosen)));
        }
    }
}

}  // namespace lilivy::ui
