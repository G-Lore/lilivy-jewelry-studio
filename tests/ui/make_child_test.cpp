// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/make_child.hpp"

#include <QDialog>
#include <QLabel>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTest>
#include <QWidget>

#include <memory>

#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

// What the parent may be is part of make_child's signature: a widget only
// under a widget, anything else under any QObject.
template <typename T, typename Parent>
concept Makeable = requires(Parent& parent) { make_child<T>(parent); };

static_assert(Makeable<QObject, QObject>);
static_assert(Makeable<QObject, QWidget>);
static_assert(Makeable<QWidget, QWidget>);
static_assert(!Makeable<QWidget, QObject>, "a widget cannot be parented to a plain QObject");

class MakeChildTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // The parent deletes the child: the guard goes null with it. Without the
    // adoption the child would outlive its parent, and leak.
    void parent_deletes_child() {
        QPointer<QObject> guard;
        {
            const auto parent = std::make_unique<QObject>();
            QObject& child = make_child<QObject>(*parent);
            QCOMPARE(child.parent(), parent.get());
            guard = &child;
        }
        QVERIFY(guard.isNull());
    }

    // Constructor arguments reach the child, and a plain widget becomes an
    // ordinary child: not a window of its own, shown with its parent.
    void widget_child_takes_arguments() {
        QWidget parent;
        const QString text = u"text"_s;
        const QLabel& label = make_child<QLabel>(parent, text);
        QCOMPARE(label.parentWidget(), &parent);
        QCOMPARE(label.text(), text);
        QVERIFY(!label.isWindow());

        parent.show();
        QVERIFY(QTest::qWaitForWindowExposed(&parent));
        QVERIFY(label.isVisible());
    }

    // A widget that is a window of its own keeps its window flags: a dialog
    // is not embedded in its parent.
    void window_child_stays_a_window() {
        QWidget parent;
        const QDialog& dialog = make_child<QDialog>(parent);
        QCOMPARE(dialog.parentWidget(), &parent);
        QVERIFY(dialog.isWindow());
        QCOMPARE(dialog.windowType(), Qt::Dialog);
    }
};

}  // namespace

int run_make_child_tests(int argc, char** argv) {
    MakeChildTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "make_child_test.moc"
