// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/view_area.hpp"

#include <QLineEdit>
#include <QObject>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTabBar>
#include <QTest>

#include <optional>

#include "lilivy/core/camera.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using core::StandardView;
using namespace Qt::StringLiterals;

class ViewAreaTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // The tabs, in order, under the grid; the grid starts with all four.
    void tabs_name_the_layouts() {
        const ViewArea area;
        QCOMPARE(area.tabs().objectName(), u"view_tabs"_s);
        QStringList titles;
        for (int index = 0; index < area.tabs().count(); ++index) {
            titles.append(area.tabs().tabText(index));
        }
        QCOMPARE(titles, (QStringList{u"Four Views"_s, u"Perspective"_s, u"Top"_s, u"Front"_s,
                                      u"Right"_s}));
        QCOMPARE(area.tabs().currentIndex(), 0);
        QCOMPARE(area.grid().maximised(), std::nullopt);
    }

    // Choosing a tab sets the layout, once; Four Views restores the grid.
    void tab_sets_the_layout() {
        ViewArea area;
        const QSignalSpy changed(&area.grid(), &ViewportGrid::maximised_changed);
        area.tabs().setCurrentIndex(ViewArea::tab_of(StandardView::Top));
        QCOMPARE(area.grid().maximised(), StandardView::Top);
        QVERIFY(area.grid().viewport(StandardView::Front).isHidden());
        QCOMPARE(changed.count(), 1);
        area.tabs().setCurrentIndex(ViewArea::tab_of(std::nullopt));
        QCOMPARE(area.grid().maximised(), std::nullopt);
        QVERIFY(!area.grid().viewport(StandardView::Front).isHidden());
        QCOMPARE(changed.count(), 2);
    }

    // A change made on the grid shows on the tab bar, without the tab bar
    // answering it with a change of its own.
    void tab_follows_the_grid() {
        ViewArea area;
        const QSignalSpy tab_changed(&area.tabs(), &QTabBar::currentChanged);
        const QSignalSpy changed(&area.grid(), &ViewportGrid::maximised_changed);
        area.grid().set_maximised(StandardView::Right);
        QCOMPARE(area.tabs().currentIndex(), ViewArea::tab_of(StandardView::Right));
        QCOMPARE(tab_changed.count(), 0);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(area.grid().maximised(), StandardView::Right);
    }

    // `view front` typed in the command line does what the Front tab
    // does, and `view four` what Four Views does.
    void typed_command_moves_the_tab() {
        ViewArea area;
        DocumentController document;
        CommandPanel panel(document, area.grid());
        auto* input = panel.findChild<QLineEdit*>(u"command_input"_s);
        QVERIFY(input != nullptr);
        QTest::keyClicks(input, u"view front"_s);
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(area.grid().maximised(), StandardView::Front);
        QCOMPARE(area.tabs().currentIndex(), ViewArea::tab_of(StandardView::Front));
        QTest::keyClicks(input, u"view four"_s);
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(area.grid().maximised(), std::nullopt);
        QCOMPARE(area.tabs().currentIndex(), 0);
    }

    // A double-click in the maximised view restores the grid and selects
    // Four Views. QTest's double-click sends no click before it.
    void double_click_moves_the_tab() {
        ViewArea area;
        area.resize(800, 600);
        area.show();
        QVERIFY(QTest::qWaitForWindowExposed(&area));
        area.tabs().setCurrentIndex(ViewArea::tab_of(StandardView::Front));
        Viewport& front = area.grid().viewport(StandardView::Front);
        QTRY_VERIFY(front.isVisible());
        QTest::mouseDClick(&front, Qt::LeftButton, Qt::NoModifier, front.rect().center());
        QCOMPARE(area.grid().maximised(), std::nullopt);
        QCOMPARE(area.tabs().currentIndex(), 0);
        QTest::mouseDClick(&front, Qt::LeftButton, Qt::NoModifier, front.rect().center());
        QCOMPARE(area.tabs().currentIndex(), ViewArea::tab_of(StandardView::Front));
    }
};

}  // namespace

int run_view_area_tests(int argc, char** argv) {
    ViewAreaTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "view_area_test.moc"
