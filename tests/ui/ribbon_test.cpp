// SPDX-License-Identifier: GPL-3.0-or-later
// The command table and what is made from it: the actions, the ribbon, the
// Quick Commands dock, and where the docks stand.
#include <kddockwidgets/qtwidgets/views/DockWidget.h>

#include <QAction>
#include <QApplication>
#include <QFile>
#include <QIcon>
#include <QImage>
#include <QLineEdit>
#include <QObject>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTabBar>
#include <QTest>
#include <QToolBar>
#include <QToolButton>
#include <QWidget>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/ui/command_actions.hpp"
#include "lilivy/ui/command_catalogue.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/quick_commands_panel.hpp"
#include "lilivy/ui/ribbon.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using KDDockWidgets::QtWidgets::DockWidget;
using namespace Qt::StringLiterals;

QString qname(std::string_view name) { return QString::fromUtf8(name.data(), std::ssize(name)); }

// The log's lines, oldest first.
QStringList log_of(const CommandPanel& panel) {
    const auto* log = panel.findChild<QPlainTextEdit*>(u"command_log"_s);
    if (log == nullptr) {
        qFatal("The command panel has no command_log");
    }
    return log->toPlainText().split(u'\n');
}

QLineEdit& input_of(const CommandPanel& panel) {
    auto* input = panel.findChild<QLineEdit*>(u"command_input"_s);
    if (input == nullptr) {
        qFatal("The command panel has no command_input");
    }
    return *input;
}

// Whether any pixel of `pixmap` is not fully transparent.
bool has_ink(const QPixmap& pixmap) {
    const QImage image = pixmap.toImage();
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixelColor(x, y).alpha() > 0) {
                return true;
            }
        }
    }
    return false;
}

// A main window, shown and active, and what the tests reach in it.
struct Shown {
    DocumentController document;
    MainWindow window{document};
    CommandPanel* panel = nullptr;
    CommandActions* actions = nullptr;

    bool open() {
        window.resize(1280, 800);
        window.show();
        if (!QTest::qWaitForWindowExposed(&window)) {
            return false;
        }
        window.activateWindow();
        if (!QTest::qWaitForWindowActive(&window)) {
            return false;
        }
        panel = window.findChild<CommandPanel*>();
        actions = window.findChild<CommandActions*>();
        return panel != nullptr && actions != nullptr;
    }

    [[nodiscard]] QAction& action(std::string_view name) const {
        QAction* found = actions->action(name);
        if (found == nullptr) {
            qFatal("No action for '%s'", std::string(name).c_str());
        }
        return *found;
    }

    [[nodiscard]] DockWidget& dock(const QString& name) const {
        auto* found = window.findChild<DockWidget*>(name);
        if (found == nullptr) {
            qFatal("No dock '%s'", qPrintable(name));
        }
        return *found;
    }

    // The dock's rectangle in the window's coordinates.
    [[nodiscard]] QRect rect_of(const QString& name) const {
        // As a QWidget: KDDockWidgets' views have a mapTo of their own.
        const QWidget& shown = dock(name);
        return {shown.mapTo(&window, QPoint(0, 0)), shown.size()};
    }
};

class RibbonTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // The table and the command line name the same commands, both ways,
    // and once each.
    void catalogue_names_every_command() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const std::vector<QString> registered = panel.command_names();
        QCOMPARE(registered.size(), kCommands.size());
        std::set<QString> listed;
        for (const CommandDescriptor& command : kCommands) {
            QVERIFY2(listed.insert(qname(command.name)).second, qPrintable(qname(command.name)));
        }
        for (const QString& name : registered) {
            QVERIFY2(listed.contains(name), qPrintable(name));
        }
    }

    // Every command with a button has an icon in the resources that renders,
    // tinted; the icon is named after the command, and its action after it.
    void every_button_has_an_icon() {
        const IconSet icons;
        int buttons = 0;
        for (const CommandDescriptor& command : kCommands) {
            if (!has_button(command)) {
                continue;
            }
            ++buttons;
            const QString file = u":/lilivy/icons/"_s + qname(icon_name(command.name)) + u".svg"_s;
            QVERIFY2(QFile::exists(file), qPrintable(file));
            const QIcon icon = icons.icon(icon_name(command.name));
            QVERIFY2(!icon.isNull(), qPrintable(file));
            for (const int size : {kPanelIconSize, kRibbonIconSize}) {
                const QPixmap normal = icon.pixmap(QSize(size, size), 1.0, QIcon::Normal);
                const QPixmap disabled = icon.pixmap(QSize(size, size), 1.0, QIcon::Disabled);
                QVERIFY2(has_ink(normal), qPrintable(file));
                QVERIFY2(normal.toImage() != disabled.toImage(), qPrintable(file));
            }
        }
        QCOMPARE(buttons, 47);
        QVERIFY(icon_name("sweep one") == "sweep-one");
        QCOMPARE(action_name("sweep one"), u"cmd_sweep_one"_s);
    }

    // The ribbon shows a tab for each tab a row names, in enum order, and
    // no other; each page holds that tab's commands.
    void tabs_are_those_the_table_names() {
        Shown shown;
        QVERIFY(shown.open());
        const auto* tabs = shown.window.findChild<QTabBar*>(u"ribbon_tabs"_s);
        QVERIFY(tabs != nullptr);
        QStringList titles;
        for (int index = 0; index < tabs->count(); ++index) {
            titles.append(tabs->tabText(index));
        }
        QCOMPARE(titles,
                 (QStringList{u"Curve"_s, u"Surface"_s, u"Solid"_s, u"Transform"_s, u"Gems"_s,
                              u"Rings"_s, u"Settings"_s, u"Render"_s, u"View"_s}));
        QCOMPARE(ribbon_tabs().size(), kRibbonTabs.size());
        for (const CommandDescriptor& command : kCommands) {
            if (!command.tab) {
                continue;
            }
            const auto* page =
                shown.window.findChild<QToolBar*>(u"ribbon_"_s + qname(tab_key(*command.tab)));
            QVERIFY(page != nullptr);
            QVERIFY2(page->actions().contains(&shown.action(command.name)),
                     qPrintable(qname(command.name)));
        }
    }

    // Triggering Box asks for its first size, as typing `box` does; three
    // answers add one box. A click on the ribbon's Box button does the same,
    // and leaves the focus in the command line.
    void box_from_the_action_and_the_button() {
        Shown shown;
        QVERIFY(shown.open());
        CommandPanel& panel = *shown.panel;
        QLineEdit& input = input_of(panel);

        shown.action("box").trigger();
        QVERIFY(panel.waiting());
        QCOMPARE(log_of(panel).last(), u"X:"_s);
        for (const QString& size : {u"10"_s, u"20"_s, u"5"_s}) {
            QTest::keyClicks(&input, size);
            QTest::keyClick(&input, Qt::Key_Return);
        }
        QVERIFY(!panel.waiting());
        QCOMPARE(shown.document.document().model().objects().size(), 1U);

        auto* tabs = shown.window.findChild<QTabBar*>(u"ribbon_tabs"_s);
        QVERIFY(tabs != nullptr);
        tabs->setCurrentIndex(2);  // Solid
        const auto* page = shown.window.findChild<QToolBar*>(u"ribbon_solid"_s);
        QVERIFY(page != nullptr);
        auto* button = qobject_cast<QToolButton*>(page->widgetForAction(&shown.action("box")));
        QVERIFY(button != nullptr);
        QVERIFY(button->isVisible());
        QCOMPARE(button->focusPolicy(), Qt::TabFocus);
        QTest::mouseClick(button, Qt::LeftButton);
        QVERIFY(panel.waiting());
        QCOMPARE(log_of(panel).last(), u"X:"_s);
        QCOMPARE(QApplication::focusWidget(), &input);
        for (const QString& size : {u"1"_s, u"2"_s, u"3"_s}) {
            QTest::keyClicks(&input, size);
            QTest::keyClick(&input, Qt::Key_Return);
        }
        QCOMPARE(shown.document.document().model().objects().size(), 2U);
    }

    // An action is enabled by what its command needs: Union by a
    // selection, Undo by something to undo; Box always.
    void actions_follow_what_they_need() {
        Shown shown;
        QVERIFY(shown.open());
        QVERIFY(!shown.action("union").isEnabled());
        QVERIFY(!shown.action("undo").isEnabled());
        QVERIFY(shown.action("box").isEnabled());
        shown.panel->run(u"box 1 1 1"_s);
        QVERIFY(shown.action("undo").isEnabled());
        QVERIFY(!shown.action("union").isEnabled());
        shown.document.select_all();
        QVERIFY(shown.action("union").isEnabled());
        QVERIFY(shown.action("delete").isEnabled());
        shown.document.select_none();
        QVERIFY(!shown.action("union").isEnabled());
    }

    // The Quick Commands grid is four buttons wide at its first width, and
    // re-flows to two when narrowed.
    void quick_grid_reflows() {
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        const IconSet icons;
        const CommandActions actions(panel, document, icons);
        // A child of a plain window, as in its dock: a window of its own
        // would be held to the platform's least window width (Windows).
        QWidget host;
        host.resize(400, 400);
        QuickCommandsPanel quick(actions);
        quick.setParent(&host);
        // Tall enough for every row at two columns: no scroll bar narrows it.
        quick.setGeometry(0, 0, quick.sizeHint().width(), 1000);
        host.show();
        QVERIFY(QTest::qWaitForWindowExposed(&host));
        QCOMPARE(quick.columns(), 4);
        const auto buttons = quick.findChildren<QToolButton*>();
        QCOMPARE(buttons.size(), std::ranges::count_if(kCommands, &CommandDescriptor::quick));
        quick.setGeometry(0, 0, (2 * kQuickButtonSize) + 12, 1000);
        QTRY_COMPARE(quick.columns(), 2);
        QTest::qWait(50);
        QCOMPARE(quick.columns(), 2);
        // No two buttons overlap.
        for (const QToolButton* one : buttons) {
            for (const QToolButton* other : buttons) {
                QVERIFY(one == other || !one->geometry().intersects(other->geometry()));
            }
        }
    }

    // A button run with the Command dock closed opens it again: the
    // command's prompt is there.
    void trigger_reopens_the_command_dock() {
        Shown shown;
        QVERIFY(shown.open());
        DockWidget& command = shown.dock(u"command"_s);
        command.forceClose();
        QVERIFY(!command.isOpen());
        shown.action("sphere").trigger();
        QVERIFY(command.isOpen());
        QVERIFY(command.isVisible());
        QVERIFY(shown.panel->waiting());
        QTRY_COMPARE(QApplication::focusWidget(), &input_of(*shown.panel));

        // Open, but behind the Layers tab: brought to the front.
        QTest::keyClick(&input_of(*shown.panel), Qt::Key_Escape);
        DockWidget& layers = shown.dock(u"layers"_s);
        layers.addDockWidgetAsTab(&command);
        layers.setAsCurrentTab();
        QVERIFY(command.isOpen());
        QTRY_VERIFY(!command.isVisible());
        shown.action("box").trigger();
        QTRY_VERIFY(command.isVisible());
        QTRY_COMPARE(QApplication::focusWidget(), &input_of(*shown.panel));
    }

    // Del with nothing typed deletes the selection, through the Delete
    // command; with text typed, it deletes a character of it.
    void delete_key_on_an_empty_line() {
        Shown shown;
        QVERIFY(shown.open());
        CommandPanel& panel = *shown.panel;
        QLineEdit& input = input_of(panel);
        input.setFocus();
        shown.panel->run(u"box 1 1 1"_s);
        shown.document.select_all();

        QTest::keyClicks(&input, u"abc"_s);
        QTest::keyClick(&input, Qt::Key_Home);
        QTest::keyClick(&input, Qt::Key_Delete);
        QCOMPARE(input.text(), u"bc"_s);
        QCOMPARE(shown.document.document().model().objects().size(), 1U);

        input.clear();
        QTest::keyClick(&input, Qt::Key_Delete);
        QCOMPARE(shown.document.document().model().objects().size(), 0U);
        QCOMPARE(log_of(panel).last(), u"Deleted 1 object"_s);

        // The keypad's Del is Del.
        shown.panel->run(u"box 1 1 1"_s);
        shown.document.select_all();
        input.setFocus();
        QTest::keyClick(&input, Qt::Key_Delete, Qt::KeypadModifier);
        QCOMPARE(shown.document.document().model().objects().size(), 0U);
    }

    // While a command waits, Del pressed in a view is not Edit > Delete: it
    // neither cancels a fillet waiting for edges nor deletes its solid.
    void delete_key_leaves_a_waiting_command() {
        Shown shown;
        QVERIFY(shown.open());
        shown.panel->run(u"box 10 10 10"_s);
        shown.document.select_all();
        shown.panel->run(u"fillet 1"_s);
        QVERIFY(shown.panel->waiting());
        auto& view = shown.window.viewports().viewport(core::StandardView::Top);
        view.setFocus();
        QTest::keyClick(&view, Qt::Key_Delete);
        QVERIFY(shown.panel->waiting());
        QCOMPARE(shown.document.document().model().objects().size(), 1U);
        QTest::keyClick(&input_of(*shown.panel), Qt::Key_Escape);
        QVERIFY(!shown.panel->waiting());
        view.setFocus();
        QTest::keyClick(&view, Qt::Key_Delete);
        QCOMPARE(shown.document.document().model().objects().size(), 0U);
    }

    // The docks stand as plan §1 draws them: Quick Commands over Recent run
    // the full height on the left, Layers over Properties on the right, and
    // the Command dock under the views only, between them.
    void docks_stand_where_the_plan_puts_them() {
        Shown shown;
        QVERIFY(shown.open());
        const QRect quick = shown.rect_of(u"quick"_s);
        const QRect recent = shown.rect_of(u"recent"_s);
        const QRect layers = shown.rect_of(u"layers"_s);
        const QRect properties = shown.rect_of(u"properties"_s);
        const QRect command = shown.rect_of(u"command"_s);
        const QRect views = QRect(shown.window.viewports().mapTo(&shown.window, QPoint(0, 0)),
                                  shown.window.viewports().size());
        QVERIFY(quick.right() < views.left());
        QVERIFY(quick.right() < command.left());
        QVERIFY(layers.left() > views.right());
        QVERIFY(layers.left() > command.right());
        QVERIFY(command.top() > views.bottom());
        QVERIFY(recent.top() > quick.bottom());
        QVERIFY(recent.right() < views.left());
        QVERIFY(recent.bottom() >= command.bottom());
        QVERIFY(properties.top() > layers.bottom());
        QVERIFY(properties.bottom() >= command.bottom());
        // Both side docks start where the views do, under a title bar as tall.
        QCOMPARE(quick.top(), layers.top());
        QVERIFY(quick.top() < views.top() + (views.height() / 4));
        // Quick Commands opens near its own width, four buttons across, or
        // five where its title bar asks for more room.
        const auto* grid = shown.window.findChild<QuickCommandsPanel*>();
        QVERIFY(grid != nullptr);
        // A screen smaller than the window asked for (GitHub's Windows
        // runners: 1024 x 768) shrinks the docks with it.
        if (shown.window.size() != QSize(1280, 800)) {
            QSKIP("The screen cannot hold the 1280 x 800 window the layout is checked at");
        }
        QVERIFY2(grid->columns() >= 4 && grid->columns() <= 5,
                 qPrintable(u"%1 columns, %2 px wide, in a %3 x %4 window"_s.arg(grid->columns())
                                .arg(grid->width())
                                .arg(shown.window.width())
                                .arg(shown.window.height())));
    }

    // A page narrower than its buttons keeps the rest under its tool bar's
    // overflow chevron.
    void narrow_page_overflows() {
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        const IconSet icons;
        const CommandActions actions(panel, document, icons);
        Ribbon ribbon(actions);
        auto* tabs = ribbon.findChild<QTabBar*>(u"ribbon_tabs"_s);
        QVERIFY(tabs != nullptr);
        tabs->setCurrentIndex(2);  // Solid: ten buttons.
        QCOMPARE(ribbon.current_tab(), RibbonTab::Solid);
        const auto* page = ribbon.findChild<QToolBar*>(u"ribbon_solid"_s);
        QVERIFY(page != nullptr);
        ribbon.resize(1200, ribbon.sizeHint().height());
        ribbon.show();
        QVERIFY(QTest::qWaitForWindowExposed(&ribbon));
        const auto* chevron = page->findChild<QToolButton*>(u"qt_toolbar_ext_button"_s);
        QVERIFY(chevron != nullptr);
        QTRY_VERIFY(!chevron->isVisible());
        ribbon.resize(200, ribbon.height());
        QTRY_VERIFY(chevron->isVisible());
    }
};

}  // namespace

int run_ribbon_tests(int argc, char** argv) {
    RibbonTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "ribbon_test.moc"
