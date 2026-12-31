// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/layers_panel.hpp"

#include <kddockwidgets/qtwidgets/views/DockWidget.h>

#include <QAbstractItemModel>
#include <QAction>
#include <QColor>
#include <QIcon>
#include <QImage>
#include <QLineEdit>
#include <QModelIndex>
#include <QObject>
#include <QPoint>
#include <QSignalSpy>
#include <QString>
#include <QTableView>
#include <QTest>
#include <QToolButton>
#include <QWidget>

#include <memory>
#include <string>
#include <utility>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"
#include "wait_for_job.hpp"

namespace lilivy::ui::test {
namespace {

using core::LayerTable;
using core::Millimetres;
using namespace Qt::StringLiterals;

// The layer table of `panel`, as its user edits it: through the view's model.
QAbstractItemModel& table_model(const QWidget& panel) {
    const auto* table = panel.findChild<QTableView*>(u"layer_table"_s);
    if (table == nullptr) {
        qFatal("The layers panel has no layer_table");
    }
    return *table->model();
}

// What a user's click on an eye or a padlock does: the cell's state is set.
bool set_checked(QAbstractItemModel& model, int row, int column, bool checked) {
    return model.setData(model.index(row, column), checked ? Qt::Checked : Qt::Unchecked,
                         Qt::CheckStateRole);
}

// Whether the centre of `view`'s picture differs from its corner, where
// nothing of a fitted scene reaches: whether something is drawn there.
bool centre_is_drawn(Viewport& view) {
    const QImage image = view.grabFramebuffer();
    return image.pixelColor(image.width() / 2, image.height() / 2) != image.pixelColor(1, 1);
}

class LayersPanelTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // Hiding the box's layer through the panel clears it from the views;
    // Edit > Undo draws it again.
    void hidden_layer_is_not_drawn() {
        DocumentController document;
        MainWindow window(document);
        auto box = geometry::make_box(Millimetres{20.0}, Millimetres{20.0}, Millimetres{10.0});
        QVERIFY(box.has_value());
        auto add =
            geometry::Edit::add_object("Box", LayerTable::kDefaultLayer, *box, Millimetres{0.05});
        QVERIFY(add.has_value());
        QVERIFY(document.push(*std::move(add)));
        // Without the construction grid, whose lines could cross the centre
        // or the corner: the test is of the box alone.
        window.viewports().set_construction_grid(false);
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.viewports().zoom_extents();

        Viewport& front = window.viewports().viewport(core::StandardView::Front);
        const bool drawn = centre_is_drawn(front);
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        QVERIFY(drawn);

        auto* panel = window.findChild<LayersPanel*>();
        QVERIFY(panel != nullptr);
        QVERIFY(set_checked(table_model(*panel), 0, LayerListModel::kVisible, false));
        QVERIFY(!document.document().layers().is_visible(LayerTable::kDefaultLayer));
        QVERIFY(!centre_is_drawn(front));

        auto* undo = window.findChild<QAction*>(u"undo"_s);
        QVERIFY(undo != nullptr);
        undo->trigger();
        QVERIFY(document.document().layers().is_visible(LayerTable::kDefaultLayer));
        QVERIFY(centre_is_drawn(front));
    }

    // The panel's edits go through the undo stack: add, rename, lock, make
    // current and remove each undo.
    void panel_edits_undo() {
        DocumentController document;
        const IconSet icons;
        LayersPanel panel(document, icons);
        QAbstractItemModel& model = table_model(panel);
        QCOMPARE(model.rowCount(), 1);

        auto* add = panel.findChild<QToolButton*>(u"add_layer"_s);
        QVERIFY(add != nullptr);
        add->click();
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.data(model.index(1, LayerListModel::kName)).toString(), u"Layer 1"_s);
        QVERIFY(panel.selected().has_value());
        const core::LayerId added = *panel.selected();

        QVERIFY(model.setData(model.index(1, LayerListModel::kName), u"Stones"_s, Qt::EditRole));
        QCOMPARE(model.data(model.index(1, LayerListModel::kName)).toString(), u"Stones"_s);
        QVERIFY(set_checked(model, 1, LayerListModel::kLocked, true));
        QVERIFY(document.document().layers().is_locked(added));
        QCOMPARE(model.data(model.index(1, LayerListModel::kLocked), Qt::CheckStateRole)
                     .value<Qt::CheckState>(),
                 Qt::Checked);

        auto* current = panel.findChild<QToolButton*>(u"make_current"_s);
        QVERIFY(current != nullptr);
        current->click();
        QCOMPARE(document.document().layers().current(), added);
        QVERIFY(!model.data(model.index(1, LayerListModel::kCurrent), Qt::DecorationRole)
                     .value<QIcon>()
                     .isNull());
        QVERIFY(model.data(model.index(0, LayerListModel::kCurrent), Qt::DecorationRole)
                    .value<QIcon>()
                    .isNull());

        document.undo();  // make current
        document.undo();  // lock
        QCOMPARE(document.document().layers().current(), LayerTable::kDefaultLayer);
        QVERIFY(!document.document().layers().is_locked(added));
        document.undo();  // rename
        QCOMPARE(model.data(model.index(1, LayerListModel::kName)).toString(), u"Layer 1"_s);
        document.undo();  // add
        QCOMPARE(model.rowCount(), 1);
        QVERIFY(!document.document().can_undo());

        document.redo();
        QCOMPARE(model.rowCount(), 2);
        // Select the restored layer, and remove it through the panel.
        panel.findChild<QTableView*>()->selectRow(1);
        auto* remove = panel.findChild<QToolButton*>(u"remove_layer"_s);
        QVERIFY(remove != nullptr);
        remove->click();
        QCOMPARE(model.rowCount(), 1);
        document.undo();
        QCOMPARE(model.rowCount(), 2);
    }

    // An undo that puts a layer back above the selected one moves the
    // selected layer down a row: the selection moves with it.
    void selection_follows_its_layer() {
        DocumentController document;
        const IconSet icons;
        LayersPanel panel(document, icons);
        auto* table = panel.findChild<QTableView*>(u"layer_table"_s);
        QVERIFY(table != nullptr);
        const core::Rgb red{.red = 255, .green = 0, .blue = 0};
        QVERIFY(document.push(geometry::Edit::add_layer("A", red)));
        QVERIFY(document.push(geometry::Edit::add_layer("B", red)));
        const core::LayerId a = document.document().layers().layers()[1].id;
        const core::LayerId b = document.document().layers().layers()[2].id;

        QVERIFY(document.push(geometry::Edit::remove_layer(a)));
        table->selectRow(1);
        QCOMPARE(panel.selected(), b);
        document.undo();
        QCOMPARE(document.document().layers().position(a), 1U);
        QCOMPARE(panel.selected(), b);
    }

    // Double-clicking a layer's current mark makes that layer current,
    // whichever row is selected.
    void double_clicked_mark_makes_its_layer_current() {
        DocumentController document;
        const IconSet icons;
        LayersPanel panel(document, icons);
        auto* table = panel.findChild<QTableView*>(u"layer_table"_s);
        QVERIFY(table != nullptr);
        const core::Rgb red{.red = 255, .green = 0, .blue = 0};
        QVERIFY(document.push(geometry::Edit::add_layer("A", red)));
        const core::LayerId a = document.document().layers().layers()[1].id;
        table->selectRow(0);

        Q_EMIT table->doubleClicked(table->model()->index(1, LayerListModel::kCurrent));
        QCOMPARE(document.document().layers().current(), a);
    }

    // Ctrl+Z undoes with the focus in a floating dock, a window of its own:
    // a floating dock is a Qt::Tool window, whose window shortcuts Qt takes
    // from its parent, the main window.
    void undo_key_works_in_a_floating_dock() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const core::Rgb red{.red = 255, .green = 0, .blue = 0};
        QVERIFY(document.push(geometry::Edit::add_layer("A", red)));

        auto* dock = window.findChild<KDDockWidgets::QtWidgets::DockWidget*>(u"layers"_s);
        QVERIFY(dock != nullptr);
        dock->setFloating(true);
        // The QWidget window, not KDDockWidgets' own window() of the same name.
        QWidget* floating = dock->QWidget::window();
        QVERIFY(floating != &window);
        floating->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(floating));
        auto* table = dock->findChild<QTableView*>(u"layer_table"_s);
        QVERIFY(table != nullptr);
        table->setFocus();

        QTest::keyClick(table, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(document.document().layers().layers().size(), 1U);
    }

    // A click on a layer's eye hides it, and Space with the eye current shows
    // it again: one undo step each. The eye's icon follows; a padlock takes
    // the same click.
    void eye_toggles_by_click_and_space() {
        DocumentController document;
        const IconSet icons;
        LayersPanel panel(document, icons);
        panel.resize(400, 300);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* table = panel.findChild<QTableView*>(u"layer_table"_s);
        QVERIFY(table != nullptr);
        QAbstractItemModel& model = *table->model();
        const QModelIndex eye = model.index(0, LayerListModel::kVisible);
        const auto eye_icon = [&model, &eye] {
            return model.data(eye, Qt::DecorationRole).value<QIcon>().cacheKey();
        };
        QCOMPARE(eye_icon(), icons.icon("layer-visible").cacheKey());

        const QPoint centre = table->visualRect(eye).center();
        QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, centre);
        QVERIFY(!document.document().layers().is_visible(LayerTable::kDefaultLayer));
        QCOMPARE(eye_icon(), icons.icon("layer-hidden").cacheKey());
        document.undo();
        QVERIFY(document.document().layers().is_visible(LayerTable::kDefaultLayer));
        QVERIFY(!document.document().can_undo());

        table->setCurrentIndex(eye);
        QTest::keyClick(table, Qt::Key_Space);
        QVERIFY(!document.document().layers().is_visible(LayerTable::kDefaultLayer));
        document.undo();
        QVERIFY(document.document().layers().is_visible(LayerTable::kDefaultLayer));
        QVERIFY(!document.document().can_undo());

        const QModelIndex padlock = model.index(0, LayerListModel::kLocked);
        QTest::mouseClick(table->viewport(), Qt::LeftButton, {},
                          table->visualRect(padlock).center());
        QVERIFY(document.document().layers().is_locked(LayerTable::kDefaultLayer));
    }

    // A layer name being edited when another document takes the place of
    // the open one is let go of: the new document's layer of the same id
    // must not get it. Nor does the selection carry over to that layer.
    void replaced_document_closes_an_open_editor() {
        DocumentController document;
        const IconSet icons;
        LayersPanel panel(document, icons);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* table = panel.findChild<QTableView*>(u"layer_table"_s);
        QVERIFY(table != nullptr);
        const QModelIndex name = table->model()->index(0, LayerListModel::kName);
        table->setCurrentIndex(name);
        table->edit(name);
        auto* editor = qobject_cast<QLineEdit*>(table->indexWidget(name));
        QVERIFY(editor != nullptr);
        editor->setText(u"Metal"_s);

        QVERIFY(document.replace_document(geometry::Document{}));
        QVERIFY(table->indexWidget(table->model()->index(0, LayerListModel::kName)) == nullptr);
        QCOMPARE(document.document().layers().layers().front().name, std::string{"Default"});
        QVERIFY(!document.document().can_undo());
        QVERIFY(!panel.selected().has_value());
    }

    // A job can land another design under the colour dialog, whose layer the
    // colour would then go to: it does not open while one runs.
    void no_colour_is_asked_for_while_a_job_runs() {
        DocumentController document;
        const IconSet icons;
        LayersPanel panel(document, icons);
        auto* const table = panel.findChild<QTableView*>();
        QVERIFY(table != nullptr);
        const QModelIndex colour = table->model()->index(0, LayerListModel::kColour);
        const auto ask = [table, &colour] { Q_EMIT table->doubleClicked(colour); };
        QVERIFY(opens_a_dialog(ask));
        const QSignalSpy rejected(&document, &DocumentController::rejected);
        QVERIFY(start_endless_job(document));
        QVERIFY(!opens_a_dialog(ask));
        QCOMPARE(rejected.count(), 1);
        document.jobs().cancel();
        QVERIFY(wait_for_job(document));
    }

    // A refused edit changes nothing and says why; an edit that would
    // change nothing is not pushed at all.
    void refused_and_empty_edits() {
        DocumentController document;
        const IconSet icons;
        LayersPanel panel(document, icons);
        QAbstractItemModel& model = table_model(panel);
        QSignalSpy rejected(&document, &DocumentController::rejected);

        QVERIFY(!model.setData(model.index(0, LayerListModel::kName), QString{}, Qt::EditRole));
        QCOMPARE(rejected.count(), 1);
        QCOMPARE(model.data(model.index(0, LayerListModel::kName)).toString(), u"Default"_s);

        // A name no design file holds would have every Save refused (#87).
        QVERIFY(!model.setData(model.index(0, LayerListModel::kName), u"a\tb"_s, Qt::EditRole));
        QCOMPARE(rejected.count(), 2);
        QCOMPARE(rejected.last().front().toString(),
                 u"That name cannot be used: it is too long, or holds a character that cannot be "
                 "shown."_s);
        QCOMPARE(model.data(model.index(0, LayerListModel::kName)).toString(), u"Default"_s);

        QVERIFY(model.setData(model.index(0, LayerListModel::kName), u"Default"_s, Qt::EditRole));
        QVERIFY(set_checked(model, 0, LayerListModel::kVisible, true));
        QVERIFY(!document.document().can_undo());
    }
};

}  // namespace

std::unique_ptr<QObject> make_layers_panel_tests() { return std::make_unique<LayersPanelTest>(); }

}  // namespace lilivy::ui::test

#include "layers_panel_test.moc"
