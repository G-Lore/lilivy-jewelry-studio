// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/properties_panel.hpp"

#include <QComboBox>
#include <QCoreApplication>
#include <QLabel>
#include <QLocale>
#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QSignalSpy>
#include <QString>
#include <QTest>
#include <QWheelEvent>
#include <QtLogging>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using core::LayerTable;
using core::Millimetres;
using namespace Qt::StringLiterals;

constexpr core::Rgb kRed{.red = 200, .green = 40, .blue = 40};

// Adds a cube of `side` millimetres named `name` to the default layer.
void add_cube(DocumentController& document, const std::string& name, double side) {
    auto shape = geometry::make_box(Millimetres{side}, Millimetres{side}, Millimetres{side});
    if (!shape) {
        qFatal("Cannot make a box");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    auto edit =
        geometry::Edit::add_object(name, LayerTable::kDefaultLayer, *shape, kDisplayDeflection);
    if (!edit || !document.push(*std::move(edit))) {
        qFatal("Cannot add a box");
        std::unreachable();
    }
}

// The panel's label named `name`.
QString text_of(const PropertiesPanel& panel, const QString& name) {
    const auto* label = panel.findChild<QLabel*>(name);
    if (label == nullptr) {
        qFatal("The panel has no %s", qPrintable(name));
        std::unreachable();
    }
    return label->text();
}

// Whether the panel shows the row of its label named `name`.
bool shown(const PropertiesPanel& panel, const QString& name) {
    const auto* label = panel.findChild<QLabel*>(name);
    if (label == nullptr) {
        qFatal("The panel has no %s", qPrintable(name));
        std::unreachable();
    }
    return !label->isHidden();
}

QComboBox& layer_combo(const PropertiesPanel& panel) {
    auto* combo = panel.findChild<QComboBox*>(u"properties_layer"_s);
    if (combo == nullptr) {
        qFatal("The panel has no properties_layer");
        std::unreachable();
    }
    return *combo;
}

// Chooses the layer named `name` in `combo`, as a click in its list does:
// the index changes, then the combo says a choice was made.
void choose(QComboBox& combo, const QString& name) {
    const int index = combo.findText(name);
    combo.setCurrentIndex(index);
    Q_EMIT combo.activated(index);
}

// Two cubes on the default layer, both selected, and a layer "B".
core::LayerId two_cubes_and_a_layer(DocumentController& document) {
    add_cube(document, "One", 10.0);
    add_cube(document, "Two", 10.0);
    if (!document.push(geometry::Edit::add_layer("B", kRed))) {
        qFatal("Cannot add a layer");
        std::unreachable();
    }
    document.select_all();
    const auto id = document.document().layers().id_of("B");
    if (!id) {
        qFatal("Layer B was not added");
        std::unreachable();
    }
    return *id;
}

class PropertiesPanelTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // Nothing selected: the document's summary. One cube: its name, kind,
    // size and volume. Two: their count.
    void summary_then_one_then_several() {
        DocumentController document;
        const PropertiesPanel panel(document);
        QCOMPARE(text_of(panel, u"properties_heading"_s), u"Nothing selected"_s);
        QCOMPARE(text_of(panel, u"properties_objects"_s), u"0"_s);
        QCOMPARE(text_of(panel, u"properties_layers"_s), u"1"_s);
        QCOMPARE(text_of(panel, u"properties_units"_s), u"Millimetres"_s);

        add_cube(document, "Cube", 10.0);
        QCOMPARE(text_of(panel, u"properties_objects"_s), u"1"_s);
        document.select_all();
        const QLocale locale;
        const QString ten = locale.toString(10.0, 'f', 3);
        QCOMPARE(text_of(panel, u"properties_heading"_s), u"Cube"_s);
        QCOMPARE(text_of(panel, u"properties_name"_s), u"Cube"_s);
        QCOMPARE(text_of(panel, u"properties_type"_s), u"Solid"_s);
        QCOMPARE(text_of(panel, u"properties_size"_s), u"%1 × %1 × %1 mm"_s.arg(ten));
        QCOMPARE(text_of(panel, u"properties_volume"_s),
                 u"%1 mm³"_s.arg(locale.toString(1000.0, 'f', 3)));

        add_cube(document, "Other", 10.0);
        document.select_all();
        QCOMPARE(text_of(panel, u"properties_heading"_s), u"2 objects"_s);
        QCOMPARE(text_of(panel, u"properties_type"_s), u"2 solids"_s);
        QCOMPARE(text_of(panel, u"properties_volume"_s),
                 u"%1 mm³"_s.arg(locale.toString(2000.0, 'f', 3)));
    }

    // Choosing a layer moves both selected objects to it, as one undo step.
    void layer_moves_several_in_one_step() {
        DocumentController document;
        const PropertiesPanel panel(document);
        const core::LayerId b = two_cubes_and_a_layer(document);
        QComboBox& combo = layer_combo(panel);
        QCOMPARE(combo.currentText(), u"Default"_s);

        choose(combo, u"B"_s);
        for (const geometry::Object& object : document.document().model().objects()) {
            QVERIFY(object.layer == b);
        }
        QCOMPARE(combo.currentText(), u"B"_s);

        document.undo();
        for (const geometry::Object& object : document.document().model().objects()) {
            QVERIFY(object.layer == LayerTable::kDefaultLayer);
        }
    }

    // A locked target refuses the move: both stay, the refusal is reported,
    // and the combo shows the layer they are still on.
    void locked_target_leaves_both() {
        DocumentController document;
        const PropertiesPanel panel(document);
        const core::LayerId b = two_cubes_and_a_layer(document);
        QVERIFY(document.push(geometry::Edit::set_layer_locked(b, true)));
        const QSignalSpy rejected(&document, &DocumentController::rejected);
        QComboBox& combo = layer_combo(panel);

        choose(combo, u"B"_s);
        QCOMPARE(rejected.count(), 1);
        for (const geometry::Object& object : document.document().model().objects()) {
            QVERIFY(object.layer == LayerTable::kDefaultLayer);
        }
        QCOMPARE(combo.currentText(), u"Default"_s);
    }

    // The wheel over the combo changes neither its choice nor the layers.
    void wheel_moves_nothing() {
        DocumentController document;
        const PropertiesPanel panel(document);
        static_cast<void>(two_cubes_and_a_layer(document));
        QComboBox& combo = layer_combo(panel);
        const QPointF centre(5.0, 5.0);
        QWheelEvent wheel(centre, combo.mapToGlobal(centre), QPoint(), QPoint(0, -120),
                          Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&combo, &wheel);
        QCOMPARE(combo.currentText(), u"Default"_s);
        for (const geometry::Object& object : document.document().model().objects()) {
            QVERIFY(object.layer == LayerTable::kDefaultLayer);
        }
    }

    // A name is shown as it is, never read as markup.
    void name_is_plain_text() {
        DocumentController document;
        const PropertiesPanel panel(document);
        add_cube(document, "<b>Bold</b>", 1.0);
        document.select_all();
        for (const QString& name : {u"properties_heading"_s, u"properties_name"_s}) {
            const auto* label = panel.findChild<QLabel*>(name);
            QVERIFY(label != nullptr);
            QCOMPARE(label->text(), u"<b>Bold</b>"_s);
            QCOMPARE(label->textFormat(), Qt::PlainText);
        }
    }

    // The kernel is asked about an object once while it is unchanged,
    // whatever else changes in the document or the selection.
    void kernel_asked_once_per_geometry() {
        DocumentController document;
        const PropertiesPanel panel(document);
        add_cube(document, "Cube", 10.0);
        document.select_all();
        QCOMPARE(panel.kernel_reads(), 1U);
        QVERIFY(document.push(geometry::Edit::add_layer("B", kRed)));
        document.select_none();
        document.select_all();
        QCOMPARE(panel.kernel_reads(), 1U);
    }

    // A metal solid shows its alloy and what it weighs cast: a 10 mm cube,
    // 1 cm³, of 18k yellow gold weighs 15.58 g. The role is not geometry,
    // so setting it asks the kernel nothing. Several objects of other
    // alloys, or plain ones among them, show "Varies", and the weight of
    // the metal solids alone.
    void metal_shows_its_alloy_and_weight() {
        DocumentController document;
        const PropertiesPanel panel(document);
        add_cube(document, "Shank", 10.0);
        add_cube(document, "Head", 10.0);
        const geometry::ObjectId shank = document.document().model().objects()[0].id;
        const geometry::ObjectId head = document.document().model().objects()[1].id;
        document.set_selection(std::array{shank});
        QVERIFY(!shown(panel, u"properties_metal"_s));
        QVERIFY(!shown(panel, u"properties_weight"_s));
        const std::uint64_t reads = panel.kernel_reads();

        QVERIFY(document.push(geometry::Edit::set_metal(shank, core::Alloy::Gold18kYellow)));
        const QLocale locale;
        QVERIFY(shown(panel, u"properties_metal"_s));
        QCOMPARE(text_of(panel, u"properties_metal"_s), u"18k yellow gold"_s);
        QCOMPARE(text_of(panel, u"properties_weight"_s),
                 u"%1 g"_s.arg(locale.toString(15.58, 'f', 2)));
        QCOMPARE(panel.kernel_reads(), reads);

        QVERIFY(document.push(geometry::Edit::set_metal(head, core::Alloy::Sterling925)));
        document.select_all();
        QCOMPARE(text_of(panel, u"properties_metal"_s), u"Varies"_s);
        QCOMPARE(text_of(panel, u"properties_weight"_s),
                 u"%1 g"_s.arg(locale.toString(15.58 + 10.40, 'f', 2)));

        QVERIFY(document.push(geometry::Edit::set_metal(head, std::nullopt)));
        QCOMPARE(text_of(panel, u"properties_metal"_s), u"Varies"_s);
        QCOMPARE(text_of(panel, u"properties_weight"_s),
                 u"%1 g"_s.arg(locale.toString(15.58, 'f', 2)));

        document.set_selection(std::array{head});
        QVERIFY(!shown(panel, u"properties_metal"_s));
        QVERIFY(!shown(panel, u"properties_weight"_s));
        document.select_none();
        QVERIFY(!shown(panel, u"properties_metal"_s));
    }

    // One gem: its cut, size, material, proportions and estimated weight,
    // none of them a metal. Several objects: the weight of the gems among
    // them alone; no gem, no gem rows.
    void gem_shows_its_cut_and_carat() {
        DocumentController document;
        const PropertiesPanel panel(document);
        const auto gem = core::Gem::make(core::Cut::RoundBrilliant,
                                         core::GemSize::diameter(Millimetres{6.5}).value(),
                                         core::GemMaterial::Sapphire, core::Frame::world());
        QVERIFY(gem.has_value());
        auto added =
            geometry::Edit::add_gem("Stone", LayerTable::kDefaultLayer, *gem, kDisplayDeflection);
        QVERIFY(added.has_value());
        QVERIFY(document.push(*std::move(added)));
        add_cube(document, "Shank", 10.0);
        const geometry::ObjectId stone = document.document().model().objects()[0].id;
        const geometry::ObjectId shank = document.document().model().objects()[1].id;
        const QLocale locale;
        const QString carat =
            u"%1 ct"_s.arg(locale.toString(core::estimate_carat(*gem).value(), 'f', 3));

        document.set_selection(std::array{stone});
        QCOMPARE(text_of(panel, u"properties_cut"_s), u"Round"_s);
        QCOMPARE(text_of(panel, u"properties_stone"_s),
                 u"%1 mm"_s.arg(locale.toString(6.5, 'f', 3)));
        QCOMPARE(text_of(panel, u"properties_material"_s), u"Sapphire"_s);
        QVERIFY2(text_of(panel, u"properties_proportions"_s).startsWith(u"Table "_s),
                 qPrintable(text_of(panel, u"properties_proportions"_s)));
        QCOMPARE(text_of(panel, u"properties_carat"_s), carat);
        QVERIFY(!shown(panel, u"properties_metal"_s));
        QVERIFY(!shown(panel, u"properties_weight"_s));

        // A gem beside a metal shank leaves the metal's alloy as it is.
        QVERIFY(document.push(geometry::Edit::set_metal(shank, core::Alloy::Gold18kYellow)));
        document.select_all();
        QVERIFY(!shown(panel, u"properties_cut"_s));
        QVERIFY(!shown(panel, u"properties_material"_s));
        QCOMPARE(text_of(panel, u"properties_carat"_s), carat);
        QCOMPARE(text_of(panel, u"properties_metal"_s), u"18k yellow gold"_s);

        document.set_selection(std::array{shank});
        QVERIFY(!shown(panel, u"properties_carat"_s));
        QVERIFY(!shown(panel, u"properties_cut"_s));
        document.select_none();
        QVERIFY(!shown(panel, u"properties_carat"_s));
    }

    // A cabochon has no table: its proportions are its dome.
    void cabochon_shows_its_dome() {
        DocumentController document;
        const PropertiesPanel panel(document);
        const auto gem = core::Gem::make(core::Cut::RoundCabochon,
                                         core::GemSize::diameter(Millimetres{8.0}).value(),
                                         core::GemMaterial::Quartz, core::Frame::world());
        QVERIFY(gem.has_value());
        auto added =
            geometry::Edit::add_gem("Dome", LayerTable::kDefaultLayer, *gem, kDisplayDeflection);
        QVERIFY(added.has_value());
        QVERIFY(document.push(*std::move(added)));
        document.set_selection(std::array{document.document().model().objects()[0].id});
        const QLocale locale;
        QCOMPARE(text_of(panel, u"properties_cut"_s), u"Round cabochon"_s);
        QCOMPARE(text_of(panel, u"properties_proportions"_s),
                 u"Dome %1 % of the width high, %2° at its edge"_s.arg(
                     locale.toString(35.0, 'f', 1), locale.toString(70.0, 'f', 2)));
        QCOMPARE(text_of(panel, u"properties_carat"_s),
                 u"%1 ct"_s.arg(locale.toString(core::estimate_carat(*gem).value(), 'f', 3)));
    }

    // A fancy cut is named, with its length and width.
    void an_oval_shows_its_cut_and_its_length_and_width() {
        DocumentController document;
        const PropertiesPanel panel(document);
        const auto gem =
            core::Gem::make(core::Cut::Oval,
                            core::GemSize::length_width(Millimetres{7.0}, Millimetres{5.0}).value(),
                            core::GemMaterial::Diamond, core::Frame::world());
        QVERIFY(gem.has_value());
        auto added =
            geometry::Edit::add_gem("Oval", LayerTable::kDefaultLayer, *gem, kDisplayDeflection);
        QVERIFY(added.has_value());
        QVERIFY(document.push(*std::move(added)));
        document.select_all();
        const QLocale locale;
        QCOMPARE(text_of(panel, u"properties_cut"_s), u"Oval"_s);
        QCOMPARE(text_of(panel, u"properties_stone"_s),
                 u"%1 × %2 mm"_s.arg(locale.toString(7.0, 'f', 3), locale.toString(5.0, 'f', 3)));
    }
};

}  // namespace

int run_properties_panel_tests(int argc, char** argv) {
    PropertiesPanelTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "properties_panel_test.moc"
