// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/command_panel.hpp"

#include <QApplication>
#include <QLineEdit>
#include <QObject>
#include <QPlainTextEdit>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QVBoxLayout>
#include <QWidget>

#include "lilivy/core/layer.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/layer_colours.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

QLineEdit& input_of(const CommandPanel& panel) {
    auto* input = panel.findChild<QLineEdit*>(u"command_input"_s);
    if (input == nullptr) {
        qFatal("The command panel has no command_input");
    }
    return *input;
}

// The log's lines, oldest first.
QStringList log_of(const CommandPanel& panel) {
    const auto* log = panel.findChild<QPlainTextEdit*>(u"command_log"_s);
    if (log == nullptr) {
        qFatal("The command panel has no command_log");
    }
    return log->toPlainText().split(u'\n');
}

// What a user does: types `line` into the input and presses Enter.
void type_line(const CommandPanel& panel, const QString& line) {
    QLineEdit& input = input_of(panel);
    QTest::keyClicks(&input, line);
    QTest::keyClick(&input, Qt::Key_Return);
}

class CommandPanelTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // A typed box goes through the undo stack: it is in the model, and a
    // typed undo takes it away again.
    void box_and_undo() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);

        type_line(panel, u"box 10 10 10"_s);
        QCOMPARE(document.document().model().objects().size(), 1U);
        QVERIFY(document.document().can_undo());

        type_line(panel, u"undo"_s);
        QCOMPARE(document.document().model().objects().size(), 0U);
        QVERIFY(document.document().can_redo());
        type_line(panel, u"redo"_s);
        QCOMPARE(document.document().model().objects().size(), 1U);
        QCOMPARE(log_of(panel).last(), u"Redone"_s);
    }

    // Ctrl+Z and Ctrl+Y typed in the command line reach Edit > Undo and
    // Redo, rather than the line's own text undo: the input has the focus
    // whenever the user has just typed a command.
    void undo_keys_reach_the_document() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        QLineEdit& input = input_of(*panel);
        input.setFocus();

        type_line(*panel, u"box 1 1 1"_s);
        QCOMPARE(document.document().model().objects().size(), 1U);
        QTest::keyClick(&input, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(document.document().model().objects().size(), 0U);
        QVERIFY(input.text().isEmpty());
        QTest::keyClick(&input, Qt::Key_Y, Qt::ControlModifier);
        QCOMPARE(document.document().model().objects().size(), 1U);
    }

    // Tab with nothing to complete leaves the key to the focus chain, so
    // the keyboard can leave the command line.
    void tab_without_a_completion_moves_on() {
        DocumentController document;
        ViewportGrid grid;
        QWidget holder;
        QVBoxLayout column(&holder);
        CommandPanel panel(document, grid);
        QLineEdit next;
        column.addWidget(&panel);
        column.addWidget(&next);
        holder.show();
        QVERIFY(QTest::qWaitForWindowExposed(&holder));
        holder.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&holder));
        QLineEdit& input = input_of(panel);
        input.setFocus();

        QTest::keyClicks(&input, u"box 1 1 1"_s);
        QTest::keyClick(&input, Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), &next);
        QCOMPARE(input.text(), u"box 1 1 1"_s);
    }

    // Up recalls the lines entered, newest first; Down walks back to the
    // line that was being typed.
    void up_recalls_history() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        QLineEdit& input = input_of(panel);

        type_line(panel, u"box 1 1 1"_s);
        type_line(panel, u"zoom extents"_s);
        QTest::keyClicks(&input, u"lay"_s);
        QTest::keyClick(&input, Qt::Key_Up);
        QCOMPARE(input.text(), u"zoom extents"_s);
        QTest::keyClick(&input, Qt::Key_Up);
        QCOMPARE(input.text(), u"box 1 1 1"_s);
        QTest::keyClick(&input, Qt::Key_Up);
        QCOMPARE(input.text(), u"box 1 1 1"_s);
        QTest::keyClick(&input, Qt::Key_Down);
        QCOMPARE(input.text(), u"zoom extents"_s);
        QTest::keyClick(&input, Qt::Key_Down);
        QCOMPARE(input.text(), u"lay"_s);
    }

    // A parse error is logged under the echoed line, with a caret at its
    // column; nothing is pushed.
    void error_has_a_caret() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);

        type_line(panel, u"box 10cm 1 1"_s);
        const QStringList lines = log_of(panel);
        QCOMPARE(lines.size(), 3);
        QCOMPARE(lines.at(0), u"> box 10cm 1 1"_s);
        QCOMPARE(lines.at(1), u"      ^"_s);
        QVERIFY2(lines.at(2).contains(u"'cm'"_s), qPrintable(lines.at(2)));
        QVERIFY(!document.document().can_undo());
    }

    // A tab in a pasted line is a space, in the echo as in the parse, so
    // the caret stays under its column.
    void caret_stays_put_after_a_tab() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);

        QLineEdit& input = input_of(panel);
        input.setText(u"box\t10cm 1 1"_s);
        QTest::keyClick(&input, Qt::Key_Return);
        const QStringList lines = log_of(panel);
        QCOMPARE(lines.at(0), u"> box 10cm 1 1"_s);
        QCOMPARE(lines.at(1), u"      ^"_s);
    }

    // The keypad's arrows, which carry the keypad modifier (as every arrow
    // does on macOS), walk the history too.
    void keypad_arrows_recall_history() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        QLineEdit& input = input_of(panel);

        type_line(panel, u"zoom extents"_s);
        QTest::keyClick(&input, Qt::Key_Up, Qt::KeypadModifier);
        QCOMPARE(input.text(), u"zoom extents"_s);
    }

    // Tab completes a unique name, and a shared start of several.
    void tab_completes() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        QLineEdit& input = input_of(panel);

        QTest::keyClicks(&input, u"z"_s);
        QTest::keyClick(&input, Qt::Key_Tab);
        QCOMPARE(input.text(), u"zoom extents "_s);

        input.clear();
        QTest::keyClicks(&input, u"la"_s);
        QTest::keyClick(&input, Qt::Key_Tab);
        QCOMPARE(input.text(), u"layer "_s);
        QTest::keyClick(&input, Qt::Key_Tab);
        QCOMPARE(input.text(), u"layer "_s);
        QCOMPARE(log_of(panel).last(), u"layer new, layer current"_s);
    }

    // `layer new` adds a layer in the palette's next colour; `layer current`
    // makes it current, and reports a name no layer has at its column.
    void layer_commands() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const core::Rgb colour = new_layer_colour(document.document().layers());

        type_line(panel, u"layer new \"Side stones\""_s);
        const auto& layers = document.document().layers();
        QCOMPARE(layers.layers().size(), 2U);
        QCOMPARE(layers.layers().back().name, "Side stones");
        QVERIFY(layers.layers().back().colour == colour);

        type_line(panel, u"l c \"Side stones\""_s);
        QCOMPARE(layers.current(), layers.layers().back().id);

        type_line(panel, u"layer current Nope"_s);
        const QStringList lines = log_of(panel);
        QCOMPARE(lines.at(lines.size() - 2), QString(2 + 14, u' ') + u'^');
        QCOMPARE(layers.current(), layers.layers().back().id);

        type_line(panel, u"undo"_s);
        QCOMPARE(layers.current(), core::LayerTable::kDefaultLayer);
    }
};

}  // namespace

int run_command_panel_tests(int argc, char** argv) {
    CommandPanelTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "command_panel_test.moc"
