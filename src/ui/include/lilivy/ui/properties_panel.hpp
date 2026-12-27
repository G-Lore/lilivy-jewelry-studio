// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QWidget>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <span>

#include "lilivy/core/alloy.hpp"

#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/document_controller.hpp"

class QComboBox;
class QEvent;
class QFormLayout;
class QLabel;
class QResizeEvent;

namespace lilivy::ui {

/// What the Properties panel calls an object, by its shape.
enum class ObjectKind : std::uint8_t {
    Solid,        ///< Solids and nothing else (`geometry::is_solids`).
    ClosedCurve,  ///< A closed curve that lies flat (`geometry::is_flat_closed_curve`).
    Curve,        ///< Any other shape with no triangles to draw.
    Surface,      ///< Anything else.
};

/// The Properties dock's content: what the selection is, read from the
/// document, again after every change to it or to the selection.
///
/// With nothing selected it says so and sums up the document: its current
/// layer, how many objects and layers it holds, and its units. With one
/// object it shows the object's name (read-only), as plain text whatever it holds, its kind
/// (`ObjectKind`), its layer, the size of its bounds, its volume if it is a solid, and how many
/// triangles and edges it is drawn with; with several, how many there are, a count of each kind,
/// their shared layer or "Varies", and the size, volume and counts of them all together. A volume
/// the kernel refuses shows a dash, with the reason as its tooltip. Numbers have a
/// decimal point in every language (`install_language`).
///
/// A long name, count of kinds or proportions breaks into lines, and the panel asks for the
/// height that takes at its width: it is no wider for them. A name of more than a few lines
/// has its middle left out, and is whole in its tooltip.
///
/// When any object shown is metal (`core::Metal`), a Metal row names its alloy, or says
/// "Varies" when the objects are of several alloys or some are plain; and a Weight row gives
/// what its metal solids weigh cast (`core::casting_weight`: volume times density), summed,
/// in grams. Plain objects and metal ones that are not solids add nothing to it. A role is not
/// geometry: the weight is worked out from the cached volume, with no kernel call.
///
/// When one object is shown and it is a gem (`core::Gem`, ADR022), rows give its cut, its
/// stone size (a diameter, or a length by a width), its material and its proportions: a
/// faceted gem's table, crown and pavilion angles and girdle, the rest (a brilliant's star,
/// lower half and culet, a step cut's culet) as the tooltip; a cabochon's dome, how high it is
/// and how steep at its edge. When any object shown is a gem, a Carat row gives what the gems
/// weigh, summed (`core::estimate_carat`): worked out in core from the gem's facets, or a
/// cabochon's dome, with no kernel call.
///
/// The layer (object name `properties_layer`) is a combo of the document's
/// layers with their colours: choosing one (a choice, not the wheel over it)
/// moves the selected objects to it,
/// as one undo step (`geometry::Edit::move_to_layer`, several as one
/// `Edit::group`). A refused move (onto a locked layer) is reported by the
/// controller (`DocumentController::rejected`) and the combo shows the
/// layer the objects are still on.
///
/// Telling an object's kind and its volume are kernel calls on the UI
/// thread, so the panel keeps what it learnt of each object under its id and
/// revision, which name one geometry for the life of the model, and lets go
/// of the entries of objects the model no longer holds, and of all of them
/// when another document replaces it (`DocumentController::document_replaced`).
class PropertiesPanel final : public QWidget {
    Q_OBJECT

public:
    /// `document` must outlive the panel.
    explicit PropertiesPanel(DocumentController& document);

    /// How many times the panel has asked the kernel about an object's
    /// geometry since it was made: once for each object it showed whose id
    /// and revision it did not already know.
    [[nodiscard]] std::uint64_t kernel_reads() const noexcept { return kernel_reads_; }

protected:
    /// Keeps the wheel from changing the layer combo.
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    /// What the kernel says of one geometry.
    struct Facts {
        ObjectKind kind = ObjectKind::Surface;
        /// For a solid only: its volume in cubic millimetres, or why the
        /// kernel refused it.
        std::expected<double, QString> volume = 0.0;
    };

    /// The metal of the objects shown: the alloy of the first metal one,
    /// whether another has another alloy or any is plain, and what the
    /// metal solids among them weigh, or why the kernel refused a volume.
    struct Metals {
        std::optional<core::Alloy> alloy;
        bool mixed = false;
        bool any_plain = false;
        std::size_t solids = 0;
        double weight = 0.0;  // Grams.
        std::optional<QString> refused;
    };

    struct CacheEntry {
        std::uint32_t revision = 0;
        Facts facts;
    };

    /// Shows the selection, or the document when nothing is selected.
    void refresh();
    /// Makes the least height what the rows shown take at the width there is.
    void ask_for_height();
    void show_nothing();
    void show_objects();
    /// Shows the metal and weight rows, or hides them when no object shown
    /// is metal.
    void show_metals(const Metals& metals);
    /// Shows the gem rows for `objects`, the objects shown, or hides them.
    void show_gems(std::span<const geometry::Object* const> objects);
    /// Counts `object`, of which the kernel says `facts`, into `metals`.
    static void count_metal(Metals& metals, const geometry::Object& object, const Facts& facts);
    /// What the kernel says of `object`, from the cache if it is there.
    [[nodiscard]] const Facts& facts_of(const geometry::Object& object);
    /// Drops the cache entries of objects the model no longer holds.
    void prune_cache();
    /// Fills the layer combo, with `Varies` first if `shared` is none.
    void fill_layers(std::optional<core::LayerId> shared);
    /// The combo's choice at `index`: moves the selection onto that layer.
    void layer_chosen(int index);
    void set_row_visible(QWidget& field, bool visible);

    DocumentController* document_;  // Not owned; outlives the panel.
    // Children of the panel, which owns them (Qt parent ownership).
    QFormLayout* form_;
    QLabel* heading_;
    QLabel* name_;
    QLabel* kind_;
    QComboBox* layer_;
    QLabel* current_layer_;
    QLabel* size_;
    QLabel* volume_;
    QLabel* metal_;
    QLabel* weight_;
    QLabel* cut_;
    QLabel* stone_;
    QLabel* material_;
    QLabel* proportions_;
    QLabel* carat_;
    QLabel* mesh_;
    QLabel* objects_;
    QLabel* layers_;
    QLabel* units_;

    std::map<geometry::ObjectId, CacheEntry> cache_;
    std::uint64_t kernel_reads_ = 0;
};

}  // namespace lilivy::ui
