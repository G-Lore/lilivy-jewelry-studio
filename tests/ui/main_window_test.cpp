// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/main_window.hpp"

#include <kddockwidgets/qtwidgets/views/DockWidget.h>

#include <QAction>
#include <QLabel>
#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTest>

#include <array>

#include "lilivy/ui/make_child.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using KDDockWidgets::QtWidgets::DockWidget;
using namespace Qt::StringLiterals;

// The action in the View menu whose object name is `name`, or null.
QAction* view_action(const MainWindow& window, const QString& name) {
    const auto* menu = window.findChild<QMenu*>(u"view"_s);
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
        MainWindow window;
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
        MainWindow window;
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        const QPointer<DockWidget> dock = window.findChild<DockWidget*>(u"command"_s);
        QVERIFY(dock != nullptr);
        QAction* restore = view_action(window, u"show_command"_s);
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
            MainWindow window;
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));

            dock = window.findChild<DockWidget*>(u"command"_s);
            QVERIFY(dock != nullptr);
            QAction* toggle = view_action(window, u"show_command"_s);
            QVERIFY(toggle != nullptr);

            toggle->trigger();
            QVERIFY(!dock->isOpen());
            QCOMPARE(dock->parent(), nullptr);
        }
        QVERIFY(dock.isNull());
    }

    // The central widget is shown inside the window.
    void central_widget_is_shown() {
        MainWindow window;
        QLabel& central = make_child<QLabel>(window, u"central"_s);
        window.set_central(central);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        QCOMPARE(central.window(), &window);
        QVERIFY(central.isVisible());
    }
};

}  // namespace

int run_main_window_tests(int argc, char** argv) {
    MainWindowTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "main_window_test.moc"
