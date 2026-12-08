// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QAbstractTableModel>
#include <QModelIndex>
#include <QVariant>
#include <QWidget>

#include <optional>
#include <vector>

#include "lilivy/core/layer.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/icons.hpp"

class QTableView;

namespace lilivy::ui {

/// The document's layers as a table, one row per layer in display order.
/// Editing a cell pushes the matching edit, so every change is undoable.
/// The current mark, the visible and the locked columns show icons from
/// the `IconSet` given: a tick, an eye or a struck eye, a closed or an open
/// padlock. The two toggles also keep their check state, which is what
/// `setData` takes; a hidden layer's name is dimmed.
class LayerListModel final : public QAbstractTableModel {
    Q_OBJECT

public:
    /// The columns, left to right.
    static constexpr int kCurrent = 0;  ///< A tick on the current layer.
    static constexpr int kName = 1;     ///< Editable.
    static constexpr int kColour = 2;   ///< A swatch.
    static constexpr int kVisible = 3;  ///< An eye: checkable.
    static constexpr int kLocked = 4;   ///< A padlock: checkable.
    static constexpr int kColumns = 5;

    /// `document` and `icons` must outlive the model.
    LayerListModel(DocumentController& document, const IconSet& icons);

    [[nodiscard]] int rowCount(const QModelIndex& parent) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation,
                                      int role) const override;
    [[nodiscard]] Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;

    /// The layer shown in `row`, if there is one.
    [[nodiscard]] std::optional<core::LayerId> layer_at(int row) const noexcept;

    /// The row that shows `layer`, if any.
    [[nodiscard]] std::optional<int> row_of(core::LayerId layer) const noexcept;

private:
    void document_changed();

    DocumentController* document_;    // Not owned; outlives the model.
    const IconSet* icons_;            // Not owned; outlives the model.
    std::vector<core::LayerId> ids_;  // The layers the views last saw, by row.
};

/// The Layers dock's content: the layer table, and icon buttons to add a
/// layer, remove the selected one and make it current (object names
/// `add_layer`, `remove_layer`, `make_current`). A click on a layer's eye or
/// padlock, or Space with that cell current, shows or hides it, locks or
/// unlocks it: one undo step each. Double-clicking a layer's current mark
/// makes it current; double-clicking its swatch picks its colour.
class LayersPanel final : public QWidget {
    Q_OBJECT

public:
    /// `document` and `icons` must outlive the panel.
    LayersPanel(DocumentController& document, const IconSet& icons);

    /// The layer selected in the table, if any.
    [[nodiscard]] std::optional<core::LayerId> selected() const;

private:
    void add_layer();
    void remove_layer();
    void make_current();
    void activated(const QModelIndex& index);

    DocumentController* document_;  // Not owned; outlives the panel.
    LayerListModel* model_;         // Children of the panel, which owns them.
    QTableView* table_;
    std::optional<core::LayerId> kept_selection_;  // Across a model reset.
};

}  // namespace lilivy::ui
