// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/main_window.hpp"

#include <kddockwidgets/qtwidgets/views/DockWidget.h>

#include <QAction>
#include <QKeySequence>
#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QStatusBar>
#include <QString>
#include <QTest>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/layers_panel.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using KDDockWidgets::QtWidgets::DockWidget;
using namespace Qt::StringLiterals;

// The action whose object name is `name` in the menu named `menu_name`, or null.
QAction* menu_action(const MainWindow& window, const QString& menu_name, const QString& name) {
    const auto* menu = window.findChild<QMenu*>(menu_name);
    if (menu == nullptr) {
        return nullptr;
    }
    for (QAction* action : menu->actions()) {
        if (action->objectName() == name) {
            return action;
        }
    }
    return nullptr;
}

class MainWindowTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // Every dock is in the shown window, open and visible, under its name,
    // and so is the placeholder it holds.
    void docks_exist() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        for (const QString& name : std::array{u"layers"_s, u"properties"_s, u"command"_s}) {
            const auto* dock = window.findChild<DockWidget*>(name);
            QVERIFY2(dock != nullptr, qPrintable(name));
            QVERIFY2(dock->isOpen(), qPrintable(name));
            QVERIFY2(dock->isVisible(), qPrintable(name));
            QVERIFY2(dock->widget() != nullptr, qPrintable(name));
            QVERIFY2(dock->widget()->isVisible(), qPrintable(name));
            QVERIFY2(!dock->widget()->isWindow(), qPrintable(name));
        }
    }

    // Closing the command dock hides it; its View action opens it again, back
    // inside the main window rather than floating.
    void command_dock_closes_and_restores() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        const QPointer<DockWidget> dock = window.findChild<DockWidget*>(u"command"_s);
        QVERIFY(dock != nullptr);
        QAction* restore = menu_action(window, u"view"_s, u"show_command"_s);
        QVERIFY(restore != nullptr);

        dock->forceClose();
        QVERIFY(!dock->isOpen());
        QVERIFY(!dock->isVisible());
        QVERIFY(!restore->isChecked());

        restore->trigger();
        QVERIFY(dock->isOpen());
        QVERIFY(dock->isVisible());
        QVERIFY(!dock->isFloating());
        QVERIFY(window.isAncestorOf(dock));
    }

    // A dock closed through its View action has no Qt parent left, so Qt
    // would not delete it: the window must. Under Valgrind and ASan a dock
    // the window failed to delete is also a leak.
    void window_deletes_a_closed_dock() {
        QPointer<DockWidget> dock;
        {
            DocumentController document;
            MainWindow window(document);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));

            dock = window.findChild<DockWidget*>(u"command"_s);
            QVERIFY(dock != nullptr);
            QAction* toggle = menu_action(window, u"view"_s, u"show_command"_s);
            QVERIFY(toggle != nullptr);

            toggle->trigger();
            QVERIFY(!dock->isOpen());
            QCOMPARE(dock->parent(), nullptr);
        }
        QVERIFY(dock.isNull());
    }

    // The viewport grid is the central widget, shown inside the window, and
    // the Layers and Command docks hold their panels.
    void grid_and_panel_are_shown() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        ViewportGrid& grid = window.viewports();
        QCOMPARE(grid.window(), &window);
        QVERIFY(grid.isVisible());
        const auto* layers = window.findChild<DockWidget*>(u"layers"_s);
        QVERIFY(layers != nullptr);
        QVERIFY(qobject_cast<LayersPanel*>(layers->widget()) != nullptr);
        const auto* command = window.findChild<DockWidget*>(u"command"_s);
        QVERIFY(command != nullptr);
        QVERIFY(qobject_cast<CommandPanel*>(command->widget()) != nullptr);
    }

    // Undo and Redo are in the Edit menu, under the standard keys and both
    // redo keys, and enabled only when there is something to undo or redo.
    void edit_menu_undoes_and_redoes() {
        DocumentController document;
        MainWindow window(document);
        QAction* undo = menu_action(window, u"edit"_s, u"undo"_s);
        QAction* redo = menu_action(window, u"edit"_s, u"redo"_s);
        QVERIFY(undo != nullptr);
        QVERIFY(redo != nullptr);
        for (const QKeySequence& key : QKeySequence::keyBindings(QKeySequence::Undo)) {
            QVERIFY(undo->shortcuts().contains(key));
        }
        QVERIFY(redo->shortcuts().contains(QKeySequence(Qt::CTRL | Qt::Key_Y)));
        QVERIFY(redo->shortcuts().contains(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)));
        QVERIFY(!undo->isEnabled());
        QVERIFY(!redo->isEnabled());

        const core::Rgb red{.red = 255, .green = 0, .blue = 0};
        QVERIFY(document.push(geometry::Edit::add_layer("Stones", red)));
        QVERIFY(undo->isEnabled());
        QVERIFY(!redo->isEnabled());

        undo->trigger();
        QCOMPARE(document.document().layers().layers().size(), 1U);
        QVERIFY(!undo->isEnabled());
        QVERIFY(redo->isEnabled());

        redo->trigger();
        QCOMPARE(document.document().layers().layers().size(), 2U);
        QVERIFY(undo->isEnabled());
        QVERIFY(!redo->isEnabled());
    }

    // Every view reads an object's geometry once, when it is added: edits of
    // its layer's name or colour, and of which layer is current, read
    // nothing again. Undoing the addition lets the object go.
    void scene_reads_only_what_changed() {
        DocumentController document;
        MainWindow window(document);
        const auto views = [&window] {
            return std::array{&window.viewports().viewport(core::StandardView::Top),
                              &window.viewports().viewport(core::StandardView::Front),
                              &window.viewports().viewport(core::StandardView::Right),
                              &window.viewports().viewport(core::StandardView::Perspective)};
        };
        const auto expect = [&views](std::uint64_t reads, std::size_t items) {
            for (const Viewport* view : views()) {
                QCOMPARE(view->reads(), reads);
                QCOMPARE(view->item_count(), items);
            }
        };
        expect(0, 0);

        auto box = geometry::make_box(core::Millimetres{2.0}, core::Millimetres{3.0},
                                      core::Millimetres{4.0});
        QVERIFY(box.has_value());
        auto add = geometry::Edit::add_object("Box", core::LayerTable::kDefaultLayer, *box,
                                              core::Millimetres{0.1});
        QVERIFY(add.has_value());
        QVERIFY(document.push(*std::move(add)));
        expect(1, 1);

        const core::LayerId metal = core::LayerTable::kDefaultLayer;
        QVERIFY(document.push(geometry::Edit::rename_layer(metal, "Metal")));
        expect(1, 1);
        const core::Rgb red{.red = 255, .green = 0, .blue = 0};
        QVERIFY(document.push(geometry::Edit::set_layer_colour(metal, red)));
        expect(1, 1);
        QVERIFY(document.push(geometry::Edit::add_layer("Stones", red)));
        const core::LayerId stones = document.document().layers().layers().back().id;
        QVERIFY(document.push(geometry::Edit::set_current_layer(stones)));
        expect(1, 1);

        // Back to the addition, and before it.
        for (int edit = 0; edit < 4; ++edit) {
            document.undo();
        }
        expect(1, 1);
        document.undo();
        expect(1, 0);
    }

    // A new shape for an object is new geometry under the same id: every
    // view reads it again, and again at its undo and its redo, each of which
    // changes the object's revision.
    void scene_reads_a_replaced_shape() {
        DocumentController document;
        MainWindow window(document);
        const auto expect = [&window](std::uint64_t reads) {
            for (const auto view : {core::StandardView::Top, core::StandardView::Front,
                                    core::StandardView::Right, core::StandardView::Perspective}) {
                QCOMPARE(window.viewports().viewport(view).reads(), reads);
                QCOMPARE(window.viewports().viewport(view).item_count(), 1U);
            }
        };
        const auto box = [](double side) {
            auto made = geometry::make_box(core::Millimetres{side}, core::Millimetres{side},
                                           core::Millimetres{side});
            if (!made) {
                qFatal("Cannot make a box");
            }
            return *std::move(made);
        };
        auto add = geometry::Edit::add_object("Box", core::LayerTable::kDefaultLayer, box(2.0),
                                              core::Millimetres{0.1});
        QVERIFY(add.has_value());
        QVERIFY(document.push(*std::move(add)));
        expect(1);

        const geometry::ObjectId id = document.document().model().objects().front().id;
        auto replace = geometry::Edit::replace_shape(id, box(3.0), core::Millimetres{0.1});
        QVERIFY(replace.has_value());
        QVERIFY(document.push(*std::move(replace)));
        expect(2);
        document.undo();
        expect(3);
        document.redo();
        expect(4);
    }

    // An edit the document refuses is reported in the status bar.
    void refused_edit_is_reported() {
        DocumentController document;
        MainWindow window(document);
        QVERIFY(!document.push(geometry::Edit::remove_layer(core::LayerTable::kDefaultLayer)));
        QCOMPARE(window.statusBar()->currentMessage(),
                 describe(geometry::EditError{core::LayerError::LastLayer}));
    }
};

}  // namespace

int run_main_window_tests(int argc, char** argv) {
    MainWindowTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "main_window_test.moc"
