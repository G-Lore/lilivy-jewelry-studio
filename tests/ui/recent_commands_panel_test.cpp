// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/recent_commands_panel.hpp"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QObject>
#include <QPoint>
#include <QString>
#include <QTest>
#include <QtLogging>

#include <utility>
#include <vector>

#include "lilivy/core/layer.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/ui/command_actions.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using core::Millimetres;
using namespace Qt::StringLiterals;

// Types `line` into the command panel and enters it.
void type(const CommandPanel& panel, const QString& line) {
    auto* input = panel.findChild<QLineEdit*>(u"command_input"_s);
    if (input == nullptr) {
        qFatal("The command panel has no command_input");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    QTest::keyClicks(input, line);
    QTest::keyClick(input, Qt::Key_Return);
}

// A command line, its actions and a Recent panel on them.
struct Rig {
    DocumentController document;
    ViewportGrid grid;
    CommandPanel panel{document, grid};
    IconSet icons;
    CommandActions actions{panel, document, icons};
    RecentCommandsPanel recent{panel, actions};
};

class RecentCommandsPanelTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // Empty, it says how it fills; a typed and a clicked command are listed
    // newest first, each once, with their actions' labels.
    void lists_each_command_once_newest_first() {
        Rig rig;
        const auto* empty = rig.recent.findChild<QLabel*>(u"recent_empty"_s);
        QVERIFY(empty != nullptr);
        QCOMPARE(empty->text(), u"Commands you run appear here."_s);
        QVERIFY(rig.recent.names().empty());

        type(rig.panel, u"zoom extents"_s);
        rig.actions.action("select all")->trigger();
        type(rig.panel, u"z e"_s);
        QCOMPARE(rig.recent.names(), (std::vector<QString>{u"zoom extents"_s, u"select all"_s}));
        const auto* list = rig.recent.findChild<QListWidget*>(u"recent_list"_s);
        QVERIFY(list != nullptr);
        QCOMPARE(list->count(), 2);
        QCOMPARE(list->item(0)->text(), u"Zoom Extents"_s);
        QCOMPARE(list->item(1)->text(), u"Select All"_s);
    }

    // No more than the last twelve.
    void keeps_the_last_twelve() {
        Rig rig;
        const std::vector<QString> names = rig.panel.command_names();
        for (const QString& name : names) {
            // Started, not run: the list is all this test reads.
            Q_EMIT rig.panel.command_started(name);
        }
        QCOMPARE(rig.recent.names().size(), kRecentCommands);
        QCOMPARE(rig.recent.names().front(), names.back());
    }

    // A double-click runs the command under it once: its first click moves
    // that command to the top, and the second half, landing on the row that
    // now shows another command, runs nothing.
    void double_click_runs_one_command() {
        Rig rig;
        auto shape = geometry::make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0});
        QVERIFY(shape.has_value());
        auto edit = geometry::Edit::add_object("Box", core::LayerTable::kDefaultLayer, *shape,
                                               kDisplayDeflection);
        QVERIFY(edit.has_value());
        QVERIFY(rig.document.push(*std::move(edit)));
        type(rig.panel, u"select all"_s);
        type(rig.panel, u"select none"_s);

        rig.recent.resize(200, 300);
        rig.recent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&rig.recent));
        auto* list = rig.recent.findChild<QListWidget*>(u"recent_list"_s);
        QVERIFY(list != nullptr);
        QCOMPARE(list->item(1)->text(), u"Select All"_s);
        // What Qt sends for a double-click: press, release, double-click,
        // release (QTest::mouseDClick sends the third alone).
        const QPoint at = list->visualItemRect(list->item(1)).center();
        const QPoint global = list->viewport()->mapToGlobal(at);
        for (const auto& [kind, buttons] :
             {std::pair{QEvent::MouseButtonPress, Qt::MouseButtons(Qt::LeftButton)},
              std::pair{QEvent::MouseButtonRelease, Qt::MouseButtons(Qt::NoButton)},
              std::pair{QEvent::MouseButtonDblClick, Qt::MouseButtons(Qt::LeftButton)},
              std::pair{QEvent::MouseButtonRelease, Qt::MouseButtons(Qt::NoButton)}}) {
            QMouseEvent event(kind, at, global, Qt::LeftButton, buttons, Qt::NoModifier);
            QCoreApplication::sendEvent(list->viewport(), &event);
        }
        QCOMPARE(rig.document.selection().ids().size(), 1U);
        QCOMPARE(rig.recent.names().front(), u"select all"_s);
    }

    // A click on a listed command runs it again.
    void click_runs_it_again() {
        Rig rig;
        auto shape = geometry::make_box(Millimetres{1.0}, Millimetres{1.0}, Millimetres{1.0});
        QVERIFY(shape.has_value());
        auto edit = geometry::Edit::add_object("Box", core::LayerTable::kDefaultLayer, *shape,
                                               kDisplayDeflection);
        QVERIFY(edit.has_value());
        QVERIFY(rig.document.push(*std::move(edit)));
        type(rig.panel, u"select all"_s);
        type(rig.panel, u"select none"_s);
        QVERIFY(rig.document.selection().ids().empty());

        rig.recent.resize(200, 300);
        rig.recent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&rig.recent));
        auto* list = rig.recent.findChild<QListWidget*>(u"recent_list"_s);
        QVERIFY(list != nullptr);
        QCOMPARE(list->item(1)->text(), u"Select All"_s);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier,
                          list->visualItemRect(list->item(1)).center());
        QCOMPARE(rig.document.selection().ids().size(), 1U);
        QCOMPARE(rig.recent.names().front(), u"select all"_s);

        // Enter on the current item runs it too.
        // Not within a double-click of the click, which would be its second half.
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        rig.document.select_none();
        QCOMPARE(list->item(1)->text(), u"Select None"_s);
        list->setCurrentRow(0);
        QTest::keyClick(list, Qt::Key_Return);
        QCOMPARE(rig.document.selection().ids().size(), 1U);
    }
};

}  // namespace

int run_recent_commands_panel_tests(int argc, char** argv) {
    RecentCommandsPanelTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "recent_commands_panel_test.moc"
