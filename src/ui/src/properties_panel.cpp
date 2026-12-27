// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/properties_panel.hpp"

#include <QColor>
#include <QComboBox>
#include <QEvent>
#include <QFormLayout>
#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QObject>
#include <QPixmap>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <numeric>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/sweep.hpp"
#include "lilivy/ui/alloy_title.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/gem_titles.hpp"
#include "lilivy/ui/language.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/panel_text.hpp"
#include "lilivy/ui/placement.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// The label column's width and a row's height, in pixels.
constexpr int kLabelWidth = 72;
constexpr int kRowHeight = 24;
/// A layer swatch's side, in pixels.
constexpr int kSwatchSide = 12;
/// Lengths and volumes are written with this many decimals.
constexpr int kDecimals = 3;
/// Weights are written with this many: a hundredth of a gram, as a
/// jeweller's scale shows.
constexpr int kWeightDecimals = 2;
/// Carats are written with this many: a thousandth of a carat, as a
/// diamond's weight is quoted.
constexpr int kCaratDecimals = 3;
/// A fraction as a percentage.
constexpr double kPercent = 100.0;

constexpr std::array kKinds{ObjectKind::Solid, ObjectKind::ClosedCurve, ObjectKind::Curve,
                            ObjectKind::Surface};

QColor to_qcolor(core::Rgb colour) { return {colour.red, colour.green, colour.blue}; }

QIcon swatch(core::Rgb colour) {
    QPixmap pixmap(kSwatchSide, kSwatchSide);
    pixmap.fill(to_qcolor(colour));
    return {pixmap};
}

QString kind_name(ObjectKind kind) {
    switch (kind) {
        case ObjectKind::Solid:
            return PropertiesPanel::tr("Solid");
        case ObjectKind::ClosedCurve:
            return PropertiesPanel::tr("Closed curve");
        case ObjectKind::Curve:
            return PropertiesPanel::tr("Curve");
        case ObjectKind::Surface:
            return PropertiesPanel::tr("Surface");
    }
    return {};
}

/// "3 solids", "1 curve": a count of one kind.
QString kind_count(ObjectKind kind, std::size_t count) {
    const auto n = static_cast<qulonglong>(count);
    switch (kind) {
        case ObjectKind::Solid:
            return count == 1 ? PropertiesPanel::tr("1 solid")
                              : PropertiesPanel::tr("%1 solids").arg(n);
        case ObjectKind::ClosedCurve:
            return count == 1 ? PropertiesPanel::tr("1 closed curve")
                              : PropertiesPanel::tr("%1 closed curves").arg(n);
        case ObjectKind::Curve:
            return count == 1 ? PropertiesPanel::tr("1 curve")
                              : PropertiesPanel::tr("%1 curves").arg(n);
        case ObjectKind::Surface:
            return count == 1 ? PropertiesPanel::tr("1 surface")
                              : PropertiesPanel::tr("%1 surfaces").arg(n);
    }
    return {};
}

/// "3 solids, 2 curves": a count of each kind there is, `counts` by kind.
QString kinds_text(const std::array<std::size_t, kKinds.size()>& counts) {
    QStringList parts;
    for (const ObjectKind kind : kKinds) {
        if (const std::size_t n = counts.at(static_cast<std::size_t>(kind)); n > 0) {
            parts.append(kind_count(kind, n));
        }
    }
    return parts.join(u", "_s);
}

QString number(double value) { return QLocale().toString(value, 'f', kDecimals); }

QString grams(double value) { return QLocale().toString(value, 'f', kWeightDecimals); }

QString locale_carats(double value) { return QLocale().toString(value, 'f', kCaratDecimals); }

QString count(std::size_t value) { return QLocale().toString(static_cast<qulonglong>(value)); }

/// The label of a form row: right aligned in its column, in the secondary
/// text colour (`#properties_label`).
QLabel& row_label(QWidget& parent, const QString& text) {
    auto& label = make_child<QLabel>(parent, text);
    label.setObjectName(u"properties_label"_s);
    label.setMinimumWidth(kLabelWidth);
    label.setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return label;
}

/// A value of a form row, named `name`.
QLabel& value_label(QWidget& parent, const QString& name) {
    auto& value = make_child<QLabel>(parent);
    value.setObjectName(name);
    // Names come from the document, and from imported files: never markup.
    value.setTextFormat(Qt::PlainText);
    value.setMinimumHeight(kRowHeight);
    value.setTextInteractionFlags(Qt::TextSelectableByMouse);
    return value;
}

}  // namespace

PropertiesPanel::PropertiesPanel(DocumentController& document)
    : document_{&document},
      form_{&make_child<QFormLayout>(*this)},
      heading_{&make_child<QLabel>(*this)},
      name_{&value_label(*this, u"properties_name"_s)},
      kind_{&value_label(*this, u"properties_type"_s)},
      layer_{&make_child<QComboBox>(*this)},
      current_layer_{&value_label(*this, u"properties_current_layer"_s)},
      size_{&value_label(*this, u"properties_size"_s)},
      volume_{&value_label(*this, u"properties_volume"_s)},
      metal_{&value_label(*this, u"properties_metal"_s)},
      weight_{&value_label(*this, u"properties_weight"_s)},
      cut_{&value_label(*this, u"properties_cut"_s)},
      stone_{&value_label(*this, u"properties_stone"_s)},
      material_{&value_label(*this, u"properties_material"_s)},
      proportions_{&value_label(*this, u"properties_proportions"_s)},
      carat_{&value_label(*this, u"properties_carat"_s)},
      mesh_{&value_label(*this, u"properties_mesh"_s)},
      objects_{&value_label(*this, u"properties_objects"_s)},
      layers_{&value_label(*this, u"properties_layers"_s)},
      units_{&value_label(*this, u"properties_units"_s)} {
    // Installed at once: a layout not yet on its widget takes the widget
    // for a parent layout.
    setLayout(form_);
    heading_->setObjectName(u"properties_heading"_s);
    heading_->setTextFormat(Qt::PlainText);
    // Broken into lines where they are long: a dock is never narrower than its
    // widest line, so on one line they would take their room from the views.
    for (QLabel* text : {heading_, name_, kind_, proportions_}) {
        text->setWordWrap(true);
        text->setMinimumWidth(1);  // Or it is as wide as its longest word.
    }
    // Not fit to be copied (`show_name`).
    name_->setTextInteractionFlags(Qt::NoTextInteraction);
    current_layer_->setTextFormat(Qt::RichText);  // The swatch; the name escaped.
    heading_->setMinimumHeight(kRowHeight);
    layer_->setObjectName(u"properties_layer"_s);
    layer_->setMinimumHeight(kRowHeight);

    form_->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form_->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form_->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
    form_->addRow(heading_);
    form_->addRow(&row_label(*this, tr("Name")), name_);
    form_->addRow(&row_label(*this, tr("Type")), kind_);
    form_->addRow(&row_label(*this, tr("Layer")), layer_);
    form_->addRow(&row_label(*this, tr("Layer")), current_layer_);
    form_->addRow(&row_label(*this, tr("Size")), size_);
    form_->addRow(&row_label(*this, tr("Volume")), volume_);
    form_->addRow(&row_label(*this, tr("Metal")), metal_);
    form_->addRow(&row_label(*this, tr("Weight")), weight_);
    form_->addRow(&row_label(*this, tr("Cut")), cut_);
    form_->addRow(&row_label(*this, tr("Stone")), stone_);
    form_->addRow(&row_label(*this, tr("Material")), material_);
    form_->addRow(&row_label(*this, tr("Proportions")), proportions_);
    form_->addRow(&row_label(*this, tr("Carat")), carat_);
    form_->addRow(&row_label(*this, tr("Mesh")), mesh_);
    form_->addRow(&row_label(*this, tr("Objects")), objects_);
    form_->addRow(&row_label(*this, tr("Layers")), layers_);
    form_->addRow(&row_label(*this, tr("Units")), units_);

    // A choice, not any change of index; and the wheel over the combo,
    // which Qt takes for a choice, is not one here (`eventFilter`).
    connect(layer_, &QComboBox::activated, this, &PropertiesPanel::layer_chosen);
    layer_->installEventFilter(this);
    // Another document's (id, revision) may name other geometry: what was
    // learnt of the old one goes, before `changed` shows the new one.
    connect(document_, &DocumentController::document_replaced, this, [this] { cache_.clear(); });
    connect(document_, &DocumentController::changed, this, &PropertiesPanel::refresh);
    connect(document_, &DocumentController::selection_changed, this, &PropertiesPanel::refresh);
    refresh();
}

void PropertiesPanel::refresh() {
    prune_cache();
    if (document_->selection().ids().empty()) {
        show_nothing();
    } else {
        show_objects();
    }
    ask_for_height();
}

void PropertiesPanel::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    ask_for_height();
}

void PropertiesPanel::ask_for_height() {
    // A form's own least height counts one line for each label, however many
    // it breaks into.
    setMinimumHeight(std::max(heightForWidth(width()), 0));
}

void PropertiesPanel::show_nothing() {
    const geometry::Document& document = document_->document();
    show_text(*heading_, tr("Nothing selected"));
    for (QWidget* field :
         std::array<QWidget*, 13>{name_, kind_, layer_, size_, volume_, metal_, weight_, cut_,
                                  stone_, material_, proportions_, carat_, mesh_}) {
        set_row_visible(*field, false);
    }
    for (QWidget* field : std::array<QWidget*, 4>{current_layer_, objects_, layers_, units_}) {
        set_row_visible(*field, true);
    }
    const core::LayerTable& layers = document.layers();
    if (const auto current = layers.layer(layers.current()); current) {
        current_layer_->setText(u"<span style=\"color:%1\">&#9632;</span> %2"_s.arg(
            to_qcolor(current->get().colour).name(),
            QString::fromStdString(current->get().name).toHtmlEscaped()));
    }
    objects_->setText(count(document.model().objects().size()));
    layers_->setText(count(layers.layers().size()));
    units_->setText(tr("Millimetres"));
}

void PropertiesPanel::show_objects() {
    const geometry::Model& model = document_->document().model();
    const auto ids = document_->selection().ids();
    for (QWidget* field : std::array<QWidget*, 4>{current_layer_, objects_, layers_, units_}) {
        set_row_visible(*field, false);
    }

    std::vector<const geometry::Object*> objects;
    objects.reserve(ids.size());
    for (const geometry::ObjectId id : ids) {
        // The selection holds only objects of the model.
        if (const auto object = model.object(id); object) {
            objects.push_back(&object->get());
        }
    }
    if (objects.empty()) {
        show_nothing();
        return;
    }

    std::array<std::size_t, kKinds.size()> kinds{};
    double volume = 0.0;
    std::size_t solids = 0;
    std::optional<QString> refused;
    std::size_t triangles = 0;
    std::size_t edges = 0;
    std::optional<core::LayerId> shared = objects.front()->layer;
    Metals metals;
    for (const geometry::Object* object : objects) {
        const Facts& facts = facts_of(*object);
        count_metal(metals, *object, facts);
        ++kinds.at(static_cast<std::size_t>(facts.kind));
        if (facts.kind == ObjectKind::Solid) {
            ++solids;
            if (facts.volume) {
                volume += *facts.volume;
            } else if (!refused) {
                refused = facts.volume.error();
            }
        }
        triangles += object->mesh.triangles.size();
        edges += object->edges.edges.size();
        if (shared && *shared != object->layer) {
            shared.reset();
        }
    }

    const bool one = objects.size() == 1;
    const QString name = QString::fromStdString(objects.front()->name);
    if (one) {
        show_name(*heading_, name);
    } else {
        show_text(*heading_, tr("%1 objects").arg(count(objects.size())));
    }
    set_row_visible(*name_, one);
    show_name(*name_, name);

    set_row_visible(*kind_, true);
    kind_->setText(one ? kind_name(facts_of(*objects.front()).kind) : kinds_text(kinds));

    set_row_visible(*layer_, true);
    fill_layers(shared);

    const auto box = bounds_of(model, ids);
    set_row_visible(*size_, box.has_value());
    if (box) {
        size_->setText(tr("%1 × %2 × %3 mm")
                           .arg(number(box->max.x - box->min.x), number(box->max.y - box->min.y),
                                number(box->max.z - box->min.z)));
    }

    set_row_visible(*volume_, solids > 0);
    if (refused) {
        volume_->setText(u"—"_s);
        volume_->setToolTip(*refused);
    } else {
        volume_->setText(tr("%1 mm³").arg(number(volume)));
        volume_->setToolTip({});
    }

    show_metals(metals);
    show_gems(objects);

    set_row_visible(*mesh_, true);
    mesh_->setText(tr("%1 triangles, %2 edges").arg(count(triangles), count(edges)));
}

void PropertiesPanel::count_metal(Metals& metals, const geometry::Object& object,
                                  const Facts& facts) {
    const auto* metal = std::get_if<core::Metal>(&object.role);
    if (metal == nullptr) {
        // A gem is neither: it has rows of its own, and leaves the metal's
        // alone.
        metals.any_plain = metals.any_plain || std::holds_alternative<core::Plain>(object.role);
        return;
    }
    if (!metals.alloy) {
        metals.alloy = metal->alloy;
    } else if (*metals.alloy != metal->alloy) {
        metals.mixed = true;
    }
    if (facts.kind != ObjectKind::Solid) {
        return;
    }
    ++metals.solids;
    if (facts.volume) {
        metals.weight += core::casting_weight(*facts.volume, metal->alloy).value();
    } else if (!metals.refused) {
        metals.refused = facts.volume.error();
    }
}

void PropertiesPanel::show_metals(const Metals& metals) {
    set_row_visible(*metal_, metals.alloy.has_value());
    if (metals.alloy) {
        metal_->setText(metals.mixed || metals.any_plain ? tr("Varies")
                                                         : alloy_title(*metals.alloy));
    }
    set_row_visible(*weight_, metals.solids > 0);
    if (metals.refused) {
        weight_->setText(u"—"_s);
        weight_->setToolTip(*metals.refused);
    } else {
        weight_->setText(tr("%1 g").arg(grams(metals.weight)));
        weight_->setToolTip({});
    }
}

void PropertiesPanel::show_gems(std::span<const geometry::Object* const> objects) {
    std::vector<const core::Gem*> gems;
    for (const geometry::Object* object : objects) {
        if (const auto* gem = std::get_if<core::Gem>(&object->role)) {
            gems.push_back(gem);
        }
    }
    const core::Gem* only = objects.size() == 1 && gems.size() == 1 ? gems.front() : nullptr;
    for (QWidget* field : std::array<QWidget*, 4>{cut_, stone_, material_, proportions_}) {
        set_row_visible(*field, only != nullptr);
    }
    if (only != nullptr) {
        const core::GemSize& size = only->size();
        cut_->setText(cut_title(only->cut()));
        stone_->setText(size.is_diameter() ? tr("%1 mm").arg(number(size.length().value()))
                                           : tr("%1 × %2 mm")
                                                 .arg(number(size.length().value()),
                                                      number(size.width().value())));
        material_->setText(gem_material_title(only->material()));
        const core::ProportionValues& values = only->proportions().values();
        const QLocale locale;
        const auto percent = [&locale](double fraction) {
            return locale.toString(fraction * kPercent, 'f', 1);
        };
        const auto degrees = [&locale](core::Degrees angle) {
            return locale.toString(angle.value(), 'f', 2);
        };
        switch (core::family(only->cut())) {
            case core::CutFamily::Brilliant:
            case core::CutFamily::Step:
                proportions_->setText(tr("Table %1 %, crown %2°, pavilion %3°, girdle %4 %")
                                          .arg(percent(values.table), degrees(values.crown_angle),
                                               degrees(values.pavilion_angle),
                                               percent(values.girdle)));
                proportions_->setToolTip(core::family(only->cut()) == core::CutFamily::Brilliant
                                             ? tr("Star %1 %, lower half %2 %, culet %3 %")
                                                   .arg(percent(values.star),
                                                        percent(values.lower_half),
                                                        percent(values.culet))
                                             : tr("Culet %1 %").arg(percent(values.culet)));
                break;
            case core::CutFamily::Cabochon: {
                const std::optional<core::Dome> cap = core::dome(*only);
                proportions_->setText(tr("Dome %1 % of the width high, %2° at its edge")
                                          .arg(percent(cap ? cap->height / cap->width : 0.0),
                                               degrees(values.crown_angle)));
                proportions_->setToolTip(QString{});
                break;
            }
        }
    }
    set_row_visible(*carat_, !gems.empty());
    const double carats = std::accumulate(
        gems.begin(), gems.end(), 0.0,
        [](double sum, const core::Gem* gem) { return sum + core::estimate_carat(*gem).value(); });
    carat_->setText(tr("%1 ct").arg(locale_carats(carats)));
}

const PropertiesPanel::Facts& PropertiesPanel::facts_of(const geometry::Object& object) {
    if (const auto found = cache_.find(object.id);
        found != cache_.end() && found->second.revision == object.revision) {
        return found->second.facts;
    }
    ++kernel_reads_;
    Facts facts;
    if (geometry::is_solids(object.shape)) {
        facts.kind = ObjectKind::Solid;
        if (auto volume = geometry::volume(object.shape); volume) {
            facts.volume = *volume;
        } else {
            facts.volume = std::unexpected(translated(volume.error().message));
        }
    } else if (geometry::is_flat_closed_curve(object.shape)) {
        facts.kind = ObjectKind::ClosedCurve;
    } else if (object.mesh.triangles.empty()) {
        facts.kind = ObjectKind::Curve;
    } else {
        facts.kind = ObjectKind::Surface;
    }
    CacheEntry& entry = cache_[object.id];
    entry = CacheEntry{.revision = object.revision, .facts = std::move(facts)};
    return entry.facts;
}

void PropertiesPanel::prune_cache() {
    const geometry::Model& model = document_->document().model();
    std::erase_if(cache_, [&model](const auto& entry) { return !model.object(entry.first); });
}

void PropertiesPanel::fill_layers(std::optional<core::LayerId> shared) {
    // Filling the combo is not a choice.
    const QSignalBlocker quiet(layer_);
    layer_->clear();
    if (!shared) {
        layer_->addItem(tr("Varies"));
    }
    for (const core::Layer& layer : document_->document().layers().layers()) {
        layer_->addItem(swatch(layer.colour), QString::fromStdString(layer.name),
                        QVariant::fromValue(layer.id.value()));
        if (shared && layer.id == *shared) {
            layer_->setCurrentIndex(layer_->count() - 1);
        }
    }
    if (!shared) {
        layer_->setCurrentIndex(0);
    }
}

void PropertiesPanel::layer_chosen(int index) {
    const QVariant chosen = layer_->itemData(index);
    if (!chosen.isValid()) {
        return;  // "Varies" is no layer.
    }
    const core::LayerId target{chosen.value<std::uint32_t>()};
    const geometry::Model& model = document_->document().model();
    std::vector<geometry::Edit> moves;
    for (const geometry::ObjectId id : document_->selection().ids()) {
        if (const auto object = model.object(id); object && object->get().layer != target) {
            moves.push_back(geometry::Edit::move_to_layer(id, target));
        }
    }
    if (moves.empty()) {
        return;
    }
    geometry::Edit edit =
        moves.size() == 1 ? std::move(moves.front()) : geometry::Edit::group(std::move(moves));
    if (!document_->push(std::move(edit))) {
        // The controller has said why (`rejected`); the document did not
        // change, so nothing else puts the combo back.
        refresh();
    }
}

bool PropertiesPanel::eventFilter(QObject* watched, QEvent* event) {
    // A wheel turned over the panel, to scroll past it, must not move the
    // selection between layers; the open list still scrolls.
    if (watched == layer_ && event->type() == QEvent::Wheel) {
        event->ignore();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void PropertiesPanel::set_row_visible(QWidget& field, bool visible) {
    form_->setRowVisible(&field, visible);
}

}  // namespace lilivy::ui
