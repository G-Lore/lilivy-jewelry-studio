// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/command_panel.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QObject>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPointF>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/surface.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/layer_colours.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"
#include "wait_for_job.hpp"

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

// Where `view` draws the world point (`x`, `y`, `z`), in its pixels.
QPoint pixel_of(const Viewport& view, float x, float y, float z) {
    const float aspect = static_cast<float>(view.width()) / static_cast<float>(view.height());
    const core::Vec3 ndc = core::transform_point(
        view.camera().projection(aspect) * view.camera().view(), {.x = x, .y = y, .z = z});
    return {
        static_cast<int>(std::lround((ndc.x + 1.0F) / 2.0F * static_cast<float>(view.width()))),
        static_cast<int>(std::lround((1.0F - ndc.y) / 2.0F * static_cast<float>(view.height())))};
}

// The centre of a circle object: its one Centre snap.
core::Point3 centre_of(const geometry::Object& circle) {
    const auto found =
        std::ranges::find(circle.snaps, core::SnapKind::Centre, &core::SnapCandidate::kind);
    if (found == circle.snaps.end()) {
        qFatal("The object has no centre");
    }
    return found->point;
}

// A click in the Top view straight down onto its plane at (`x`, `y`): what
// the view would report, short of a projection, which only object snaps
// read, and a document with no objects has none.
PickRequest top_click(float x, float y) {
    return {.view = core::StandardView::Top,
            .ray = {.origin = {.x = x, .y = y, .z = 10.0F}, .direction = {.x = 0, .y = 0, .z = -1}},
            .view_projection = core::Mat4::identity(),
            .width = 100.0F,
            .height = 100.0F,
            .x = 50.0F,
            .y = 50.0F};
}

// Whether `actual` is (`x`, `y`, `z`), to `tolerance`; says where it is if not.
bool is_at(const core::Point3& actual, double x, double y, double z, double tolerance = 1e-9) {
    const bool close = std::abs(actual.x - x) < tolerance && std::abs(actual.y - y) < tolerance &&
                       std::abs(actual.z - z) < tolerance;
    if (!close) {
        qWarning("At %g, %g, %g", actual.x, actual.y, actual.z);
    }
    return close;
}

// Whether the direction `actual` is (`x`, `y`, `z`), to `tolerance`.
bool is_at(const core::Vector3& actual, double x, double y, double z, double tolerance = 1e-9) {
    return is_at(core::Point3{.x = actual.x, .y = actual.y, .z = actual.z}, x, y, z, tolerance);
}

// The two ends of the line object `line`, from and to.
std::pair<core::Point3, core::Point3> ends_of(const geometry::Object& line) {
    if (line.edges.edges.empty() || line.edges.edges.front().points.size() < 2) {
        qFatal("The object is not a line");
    }
    const std::vector<core::Point3>& points = line.edges.edges.front().points;
    return {points.front(), points.back()};
}

// A main window, shown and active, holding a 10 mm cube from the origin,
// selected, with a command waiting for its edges once `start` has typed it.
struct CubeToRound {
    DocumentController document;
    MainWindow window{document};
    CommandPanel* panel = nullptr;
    geometry::ObjectId cube{0};

    bool open() {
        window.resize(1000, 800);
        window.show();
        if (!QTest::qWaitForWindowExposed(&window)) {
            return false;
        }
        window.activateWindow();
        if (!QTest::qWaitForWindowActive(&window)) {
            return false;
        }
        panel = window.findChild<CommandPanel*>();
        if (panel == nullptr) {
            return false;
        }
        type_line(*panel, u"box 10 10 10"_s);
        cube = document.document().model().objects().front().id;
        document.set_selection(std::array{cube});
        return true;
    }

    [[nodiscard]] Viewport& top() const {
        return window.viewports().viewport(core::StandardView::Top);
    }

    // A click in the Top view, `offset` pixels from where it draws
    // (`x`, `y`) on the cube's top face.
    void click(float x, float y, QPoint offset = {}) const {
        Viewport& view = top();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                          pixel_of(view, x, y, 10.0F) + offset);
    }

    [[nodiscard]] double volume() const {
        return geometry::volume(document.document().model().objects().front().shape).value_or(-1.0);
    }
};

class CommandPanelTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // Every test starts from the default settings (all ui tests share one
    // file): a test that fails before it restores a switch it turned off
    // must not take the tests after it down too.
    void init() { QSettings{}.clear(); }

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

    // Another document taking the place of the open one cancels a command
    // that waits, saying why: it has none of the objects the command took.
    void replacing_the_document_cancels_a_wait() {
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        type_line(panel, u"box"_s);
        QVERIFY(panel.waiting());
        QVERIFY(document.replace_document(geometry::Document{}));
        QVERIFY(!panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Cancelled: another document was opened"_s);
    }

    // Each line run says once what came of it (`settled`), when it is over:
    // the last line logged, and whether it did what it was asked.
    void a_command_says_what_came_of_it() {
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        std::vector<std::pair<QString, bool>> settled;
        connect(&panel, &CommandPanel::settled, &panel,
                [&settled](const QString& text, bool done) { settled.emplace_back(text, done); });
        const auto expect = [&settled, &panel](bool done) {
            const bool once = settled.size() == 1 && settled.front().second == done &&
                              settled.front().first == log_of(panel).last();
            if (!once) {
                qWarning("%zu said, the log ends %s", settled.size(),
                         qUtf8Printable(log_of(panel).last()));
            }
            settled.clear();
            return once;
        };
        panel.run(u"box 10 10 10"_s);
        QVERIFY(expect(true));
        panel.run(u"no such command"_s);
        QVERIFY(expect(false));
        panel.run(u"ring rail us 17"_s);
        QVERIFY(expect(false));
        panel.run(u"redo"_s);  // Nothing to redo: nothing changed.
        QVERIFY(expect(false));
        panel.run(u"zoom extents"_s);  // It changes nothing, and is done.
        QVERIFY(expect(true));
        panel.run(u"render no-such-word"_s);
        QVERIFY(expect(false));

        // One that waits says so when the wait ends, cut short by another
        // line included.
        panel.run(u"ring rail"_s);
        QVERIFY(settled.empty());
        panel.run(u"ring rail us"_s);
        QCOMPARE(settled, (std::vector{std::pair{u"Cancelled"_s, false}}));
        settled.clear();
        type_line(panel, u"7"_s);
        QVERIFY(expect(true));
        panel.run(u"box"_s);
        panel.escape();
        QVERIFY(expect(false));

        // A wait for edges, finished and with none picked.
        document.set_selection(std::array{document.document().model().objects().front().id});
        panel.run(u"fillet 1"_s);
        QVERIFY(settled.empty());
        QTest::keyClick(&input_of(panel), Qt::Key_Return);
        QVERIFY(expect(false));

        // A wait for points on surfaces, with a gem placed and with none.
        panel.run(u"gem round 2"_s);
        type_line(panel, u"0,0,20"_s);
        QVERIFY(settled.empty());
        QTest::keyClick(&input_of(panel), Qt::Key_Return);
        QVERIFY(expect(true));
        panel.run(u"gem round 2"_s);
        QTest::keyClick(&input_of(panel), Qt::Key_Return);
        QVERIFY(expect(false));
        // Cut short, it keeps the gem it placed, and is done.
        panel.run(u"gem round 2"_s);
        type_line(panel, u"0,0,30"_s);
        panel.run(u"zoom extents"_s);
        QCOMPARE(settled.size(), 2U);
        QCOMPARE(settled.front(), (std::pair{u"Finished: 1 placed"_s, true}));
    }

    // A wait for points on surfaces says what came of each: how many are
    // placed, and why one was not.
    void a_surface_wait_counts_what_it_places() {
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        std::vector<std::pair<QString, std::size_t>> answers;
        connect(&panel, &CommandPanel::surface_answered, &panel,
                [&answers](const QString& text, std::size_t placed) {
                    answers.emplace_back(text, placed);
                });
        panel.run(u"box 10 10 10"_s);
        panel.run(u"gem round 2"_s);
        QVERIFY(answers.empty());
        QVERIFY(panel.take_click(top_click(50.0F, 50.0F)));  // Off the box.
        QCOMPARE(answers.size(), 1U);
        QCOMPARE(answers.back().second, 0U);
        QVERIFY2(answers.back().first.startsWith(u"No surface is there"),
                 qPrintable(answers.back().first));
        PickRequest on_top = top_click(5.0F, 5.0F);
        on_top.ray.origin.z = 50.0F;
        QVERIFY(panel.take_click(on_top));
        type_line(panel, u"0,0,30"_s);
        type_line(panel, u"nowhere"_s);
        QCOMPARE(answers.size(), 4U);
        QCOMPARE(answers.at(1).second, 1U);
        QVERIFY2(answers.at(1).first.startsWith(u"Added Round"), qPrintable(answers.at(1).first));
        QCOMPARE(answers.at(2).second, 2U);
        QCOMPARE(answers.at(3), (std::pair{log_of(panel).last(), std::size_t{2}}));
        // Not said of any other wait's clicks.
        panel.run(u"line"_s);
        QVERIFY(panel.take_click(top_click(1.0F, 1.0F)));
        QCOMPARE(answers.size(), 4U);
    }

    // A command that starts a job says what came of it when the job lands or
    // fails, and one refused while it runs says so at once.
    void a_job_settles_when_it_ends() {
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        panel.run(u"box 10 10 10"_s);
        panel.run(u"sphere 0,0,0 5"_s);
        document.select_all();
        std::vector<std::pair<QString, bool>> settled;
        connect(&panel, &CommandPanel::settled, &panel,
                [&settled](const QString& text, bool done) { settled.emplace_back(text, done); });
        panel.run(u"union"_s);
        QVERIFY(document.busy());
        QVERIFY(settled.empty());
        panel.run(u"box 1 1 1"_s);
        QCOMPARE(settled.size(), 1U);
        QVERIFY(!settled.back().second);
        QVERIFY(wait_for_job(document));
        QCOMPARE(settled.size(), 2U);
        QVERIFY(settled.back().second);
        QCOMPARE(settled.back().first, log_of(panel).last());
        QCOMPARE(document.document().model().objects().size(), 1U);

        document.undo();
        document.select_all();
        panel.run(u"union"_s);
        panel.escape();
        QVERIFY(wait_for_job(document));
        QCOMPARE(settled.size(), 3U);
        QCOMPARE(settled.back(), (std::pair{u"Cancelled"_s, false}));

        // A job that is no command's says nothing here.
        QVERIFY(document.jobs().start(
            u"Other"_s, {},
            [](std::span<const JobInput> /*inputs*/, const geometry::Interrupt& /*interrupt*/)
                -> std::expected<Landing, geometry::GeometryError> {
                return std::unexpected(
                    geometry::GeometryError{.kind = geometry::GeometryErrorKind::KernelFailure,
                                            .message = core::Message::verbatim("no")});
            }));
        QVERIFY(wait_for_job(document));
        QCOMPARE(settled.size(), 3U);
    }

    // `run`, what a button does, cancels a fillet that waits for its edges,
    // as Esc would, then echoes and starts its own command, which asks for
    // its first argument; it leaves the typed history alone, so Up recalls
    // the last line typed, not the button's.
    void run_cancels_a_wait_and_leaves_history() {
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        type_line(panel, u"box 10 10 10"_s);
        document.set_selection(std::array{document.document().model().objects().front().id});
        type_line(panel, u"fillet 1"_s);
        QVERIFY(panel.waiting());
        QStringList started;
        connect(&panel, &CommandPanel::command_started, &panel,
                [&started](const QString& name) { started.append(name); });

        panel.run(u"box"_s);
        const QStringList log = log_of(panel);
        QCOMPARE(log.mid(log.size() - 3), (QStringList{u"Cancelled"_s, u"> box"_s, u"X:"_s}));
        QVERIFY(panel.waiting());
        QCOMPARE(started, QStringList{u"box"_s});
        QCOMPARE(document.document().model().objects().size(), 1U);

        QLineEdit& input = input_of(panel);
        QTest::keyClick(&input, Qt::Key_Escape);
        QVERIFY(!panel.waiting());
        QTest::keyClick(&input, Qt::Key_Up);
        QCOMPARE(input.text(), u"fillet 1"_s);
        QTest::keyClick(&input, Qt::Key_Up);
        QCOMPARE(input.text(), u"box 10 10 10"_s);

        // A typed command is announced too, by its full name.
        input.clear();
        type_line(panel, u"z e"_s);
        QCOMPARE(started, (QStringList{u"box"_s, u"zoom extents"_s}));
    }

    // `move`, `rotate` and `scale` place the selected box in place, each as
    // one undo step; `rotate` and `scale` work about the box's centre, and
    // `rotate` about the Top view's normal, unless given another axis.
    void move_rotate_and_scale_the_selection() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        type_line(panel, u"move 1,0,0"_s);
        QCOMPARE(log_of(panel).last(), u"Nothing is selected"_s);

        type_line(panel, u"box 10 20 5"_s);  // Centre (5, 10, 2.5).
        const geometry::ObjectId box = document.document().model().objects().front().id;
        document.set_selection(std::array{box});
        const auto bounds = [&document] {
            return core::bounds(document.document().model().objects().front().mesh)
                .value_or(core::Aabb{});
        };
        const auto near = [](const core::Point3& actual, double x, double y, double z) {
            constexpr double kTolerance = 1e-6;
            return std::abs(actual.x - x) < kTolerance && std::abs(actual.y - y) < kTolerance &&
                   std::abs(actual.z - z) < kTolerance;
        };
        const auto check = [&](const QString& line, const QString& done, core::Point3 min,
                               core::Point3 max) {
            type_line(panel, line);
            QCOMPARE(log_of(panel).last(), done);
            QVERIFY2(
                near(bounds().min, min.x, min.y, min.z) && near(bounds().max, max.x, max.y, max.z),
                qPrintable(line));
            QCOMPARE(document.document().model().objects().front().id, box);
            document.undo();  // One step takes it all back.
            QVERIFY2(near(bounds().min, 0.0, 0.0, 0.0) && near(bounds().max, 10.0, 20.0, 5.0),
                     qPrintable(line));
        };
        check(u"move 1,0,-2"_s, u"Moved 1 object"_s, {.x = 1.0, .y = 0.0, .z = -2.0},
              {.x = 11.0, .y = 20.0, .z = 3.0});
        check(u"rotate 90"_s, u"Rotated 1 object"_s, {.x = -5.0, .y = 5.0, .z = 0.0},
              {.x = 15.0, .y = 15.0, .z = 5.0});
        check(u"rotate 90deg 0,0 0,0,1"_s, u"Rotated 1 object"_s, {.x = -20.0, .y = 0.0, .z = 0.0},
              {.x = 0.0, .y = 10.0, .z = 5.0});
        check(u"scale 2"_s, u"Scaled 1 object"_s, {.x = -5.0, .y = -10.0, .z = -2.5},
              {.x = 15.0, .y = 30.0, .z = 7.5});

        type_line(panel, u"scale 0"_s);
        QCOMPARE(log_of(panel).last(), u"The factor must be above 0"_s);
        type_line(panel, u"rotate 10 0,0 0,0,0"_s);
        QCOMPARE(log_of(panel).last(), u"The axis direction has no length"_s);
        type_line(panel, u"move 2000,0,0"_s);
        QVERIFY2(log_of(panel).last().contains(u"beyond"_s), qPrintable(log_of(panel).last()));
        QVERIFY(is_at(bounds().min, 0.0, 0.0, 0.0));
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

        type_line(panel, u"la c \"Side stones\""_s);
        QCOMPARE(layers.current(), layers.layers().back().id);

        type_line(panel, u"layer current Nope"_s);
        const QStringList lines = log_of(panel);
        QCOMPARE(lines.at(lines.size() - 2), QString(2 + 14, u' ') + u'^');
        QCOMPARE(layers.current(), layers.layers().back().id);

        type_line(panel, u"undo"_s);
        QCOMPARE(layers.current(), core::LayerTable::kDefaultLayer);
    }

    // A circle is a curve: an object with edges and no faces. A torus is a
    // solid, with faces. Each is one undo step.
    void circle_is_a_line_and_torus_a_solid() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto objects = [&document] { return document.document().model().objects(); };

        type_line(panel, u"circle 0,0 5"_s);
        QCOMPARE(log_of(panel).last(), u"Added a circle of radius 5 mm"_s);
        QCOMPARE(objects().size(), 1U);
        QVERIFY(objects().back().mesh.triangles.empty());
        QCOMPARE(objects().back().edges.edges.size(), 1U);
        QVERIFY(objects().back().edges.edges.front().points.size() > 8);

        type_line(panel, u"torus 0,0,0 0,0,1 9 1"_s);
        QCOMPARE(log_of(panel).last(), u"Added a torus of radii 9 and 1 mm"_s);
        QCOMPARE(objects().size(), 2U);
        QVERIFY(!objects().back().mesh.triangles.empty());

        type_line(panel, u"undo"_s);
        QCOMPARE(objects().size(), 1U);
    }

    // Every new command adds one object from what is typed; the ones that
    // take a run of points close it when the last point is the first.
    void curves_and_solids_from_points() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto objects = [&document] { return document.document().model().objects(); };
        const auto added = [&](const QString& line, const QString& done, std::size_t edges) {
            type_line(panel, line);
            QCOMPARE(log_of(panel).last(), done);
            QCOMPARE(objects().back().edges.edges.size(), edges);
        };

        added(u"line 0,0 1,1,1"_s, u"Added a line"_s, 1);
        added(u"polyline 0,0 2,0 2,2"_s, u"Added a polyline of 3 points"_s, 2);
        added(u"polyline 0,0 2,0 2,2 0,0"_s, u"Added a closed polyline of 3 points"_s, 3);
        added(u"arc 2,0 0,2 -2,0"_s, u"Added an arc"_s, 1);
        added(u"curve 0,0 1,2 3,1"_s, u"Added a curve through 3 points"_s, 1);
        added(u"curve 0,0 1,2 3,1 0,0"_s, u"Added a closed curve through 3 points"_s, 1);
        added(u"rectangle 0,0 3,2"_s, u"Added a 3 × 2 mm rectangle"_s, 4);
        added(u"sphere 0,0,0 2"_s, u"Added a sphere of radius 2 mm"_s, 3);
        added(u"cylinder 0,0,0 0,0,1 2 3"_s, u"Added a cylinder of radius 2 mm and height 3 mm"_s,
              3);
        added(u"cone 0,0,0 1,0,0 2 0 3"_s, u"Added a cone of radii 2 and 0 mm and height 3 mm"_s,
              3);
        QCOMPARE(objects().size(), 10U);
        for (const auto& object : objects().last(3)) {
            QVERIFY(!object.mesh.triangles.empty());
        }
    }

    // A rail and then a smaller circle across it, picked in that order,
    // sweep into one tube round the rail, 2 mm thick, with the inputs kept;
    // picked the other way round, the big circle would go round the small
    // one. Too few picked is logged as what the command wants, and adds
    // nothing.
    void sweep_one_takes_the_rail_first() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto objects = [&document] { return document.document().model().objects(); };
        const auto add = [&document](const auto& shape) {
            QVERIFY(shape.has_value());
            auto edit = geometry::Edit::add_object("Circle", document.document().layers().current(),
                                                   *shape, core::Millimetres{0.01});
            QVERIFY(edit.has_value());
            QVERIFY(document.push(*std::move(edit)));
        };
        add(geometry::make_circle(core::Point3{0.0, 0.0, 0.0}, core::Vector3{0.0, 0.0, 1.0},
                                  core::Millimetres{10.0}));
        add(geometry::make_circle(core::Point3{10.0, 0.0, 0.0}, core::Vector3{0.0, 1.0, 0.0},
                                  core::Millimetres{1.0}));
        QCOMPARE(objects().size(), 2U);
        const std::array<geometry::ObjectId, 2> picked{objects()[0].id, objects()[1].id};

        document.set_selection(std::span{picked}.first(1));
        type_line(panel, u"sweep one"_s);
        QVERIFY2(log_of(panel).last().contains(u"rail"_s), qPrintable(log_of(panel).last()));
        QCOMPARE(objects().size(), 2U);

        document.set_selection(picked);
        type_line(panel, u"sw o"_s);
        QCOMPARE(log_of(panel).last(), u"Swept 1 profile along the rail"_s);
        QCOMPARE(objects().size(), 3U);
        const auto box = core::bounds(objects().back().mesh);
        QVERIFY(box.has_value());
        QVERIFY2(std::abs(box->max.z - 1.0) < 0.05 && std::abs(box->max.x - 11.0) < 0.05,
                 qPrintable(u"%1, %2"_s.arg(box->max.x).arg(box->max.z)));
    }

    // Typed closed curves, selected, extrude, revolve and loft into solids;
    // several curves extrude in one undo step.
    void extrude_revolve_and_loft_the_selection() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto objects = [&document] { return document.document().model().objects(); };

        type_line(panel, u"extrude 0,0,4"_s);
        QVERIFY2(log_of(panel).last().contains(u"Select one curve or more"_s),
                 qPrintable(log_of(panel).last()));

        type_line(panel, u"rectangle 0,0 2,3"_s);
        type_line(panel, u"rectangle 0,0,4 2,3,4"_s);
        document.select_all();
        type_line(panel, u"loft"_s);
        QCOMPARE(log_of(panel).last(), u"Lofted 2 sections"_s);
        // Capped: the closed rectangles make the 2 × 3 × 4 prism.
        QVERIFY(std::abs(geometry::volume(objects().back().shape).value_or(0.0) - 24.0) < 1e-3);
        QCOMPARE(objects().size(), 3U);
        QVERIFY(!objects().back().mesh.triangles.empty());

        document.set_selection(std::array{objects()[0].id, objects()[1].id});
        type_line(panel, u"extrude 0,0,1"_s);
        QCOMPARE(log_of(panel).last(), u"Extruded 2 curves"_s);
        QCOMPARE(objects().size(), 5U);
        type_line(panel, u"undo"_s);
        QCOMPARE(objects().size(), 3U);

        type_line(panel, u"rectangle 2,0 3,4"_s);
        document.set_selection(std::array{objects().back().id});
        type_line(panel, u"revolve 0,0 0,1 90"_s);
        QCOMPARE(log_of(panel).last(), u"Revolved 1 curve 90°"_s);
        // A quarter of the tube of radii 2 and 3, 4 tall: 5π.
        QVERIFY(std::abs(geometry::volume(objects().back().shape).value_or(0.0) -
                         (5 * std::numbers::pi)) < 1e-3);
        QCOMPARE(objects().size(), 5U);
        QVERIFY(!objects().back().mesh.triangles.empty());
    }

    // A closed curve that does not lie flat bounds no face to cap with: it
    // extrudes into a surface, not a refusal. Of several curves, the one
    // refused is named by its place in the selection, and none is added.
    void bent_closed_curve_extrudes_to_a_surface() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto objects = [&document] { return document.document().model().objects(); };

        type_line(panel, u"polyline 0,0 5,0 5,5,2 0,5 0,0"_s);
        QCOMPARE(log_of(panel).last(), u"Added a closed polyline of 4 points"_s);
        document.select_all();
        type_line(panel, u"extrude 0,0,1"_s);
        QCOMPARE(log_of(panel).last(), u"Extruded 1 curve"_s);
        QCOMPARE(objects().size(), 2U);
        QVERIFY(!objects().back().mesh.triangles.empty());

        type_line(panel, u"box 1 1 1"_s);
        document.set_selection(std::array{objects()[0].id, objects()[2].id});
        type_line(panel, u"extrude 0,0,1"_s);
        QVERIFY2(log_of(panel).last().startsWith(u"Curve 2: "_s), qPrintable(log_of(panel).last()));
        QCOMPARE(objects().size(), 3U);
    }

    // A sphere and a box, picked in that order and united, become one
    // object named as the sphere is and on its layer, not the current one.
    // The inputs go in the same undo step: undo brings both back, in their
    // order, and the selection keeps none of the ids the union removed.
    void union_replaces_the_selection() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto objects = [&document] { return document.document().model().objects(); };

        type_line(panel, u"box 10 10 10"_s);
        type_line(panel, u"layer new Gems"_s);
        type_line(panel, u"layer current Gems"_s);
        type_line(panel, u"sphere 0,0 6"_s);
        type_line(panel, u"layer new Metal"_s);
        type_line(panel, u"layer current Metal"_s);
        QCOMPARE(objects().size(), 2U);
        const std::array<geometry::ObjectId, 2> before{objects()[0].id, objects()[1].id};
        const core::LayerId box_layer = objects()[0].layer;
        const core::LayerId gems = objects()[1].layer;
        QVERIFY(box_layer != gems);

        document.set_selection(std::array{before[1]});
        type_line(panel, u"union"_s);
        QVERIFY2(log_of(panel).last().contains(u"Select two solids or more"_s),
                 qPrintable(log_of(panel).last()));

        document.set_selection(std::array{before[1], before[0]});
        type_line(panel, u"union"_s);
        QVERIFY(wait_for_job(document));
        QCOMPARE(log_of(panel).last(), u"United 2 objects"_s);
        QCOMPARE(objects().size(), 1U);
        QCOMPARE(objects().front().name, "Sphere");
        QVERIFY(objects().front().layer == gems);
        QVERIFY(!objects().front().mesh.triangles.empty());
        // The box and the sphere, less the octant of the sphere they share.
        const double octant = 36.0 * std::numbers::pi;
        QVERIFY(std::abs(geometry::volume(objects().front().shape).value_or(0.0) -
                         (1000.0 + (288.0 * std::numbers::pi) - octant)) < 1e-3);
        QVERIFY(document.selection().empty());

        type_line(panel, u"undo"_s);
        QCOMPARE(objects().size(), 2U);
        QVERIFY(objects()[0].id == before[0] && objects()[1].id == before[1]);
        QVERIFY(document.selection().empty());
    }

    // The first picked is the target, and the rest are taken from it; the
    // result keeps the target's name. Intersection takes exactly two, and
    // a refusal from the geometry changes nothing.
    void difference_and_intersection() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto objects = [&document] { return document.document().model().objects(); };
        const auto ids = [&objects] {
            std::vector<geometry::ObjectId> all;
            for (const auto& object : objects()) {
                all.push_back(object.id);
            }
            return all;
        };

        type_line(panel, u"box 10 10 10"_s);
        type_line(panel, u"sphere 0,0 6"_s);
        document.set_selection(ids());
        type_line(panel, u"difference"_s);
        QVERIFY(wait_for_job(document));
        QCOMPARE(log_of(panel).last(), u"Took 1 tool from the target"_s);
        QCOMPARE(objects().size(), 1U);
        QCOMPARE(objects().front().name, "Box");
        QVERIFY(std::abs(geometry::volume(objects().front().shape).value_or(0.0) -
                         (1000.0 - (36.0 * std::numbers::pi))) < 1e-3);

        type_line(panel, u"sphere 50,0 2"_s);
        type_line(panel, u"sphere 60,0 2"_s);
        document.set_selection(ids());
        type_line(panel, u"intersection"_s);
        QVERIFY2(log_of(panel).last().contains(u"Select the two solids"_s),
                 qPrintable(log_of(panel).last()));
        document.set_selection(std::array{ids()[1], ids()[2]});
        type_line(panel, u"intersection"_s);
        QVERIFY(wait_for_job(document));
        QVERIFY2(log_of(panel).last().contains(u"do not overlap"_s),
                 qPrintable(log_of(panel).last()));
        QCOMPARE(objects().size(), 3U);
        QCOMPARE(document.selection().ids().size(), 2U);
    }

    // `metal` casts the selection in an alloy typed by its key, in either
    // case, or makes it plain with `none`, as one undo step that leaves the
    // geometry's revision alone; an unknown alloy is refused at its column,
    // and so is an object on a locked layer.
    void metal_sets_the_role_of_the_selection() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        type_line(panel, u"metal 18k-yellow"_s);
        QCOMPARE(log_of(panel).last(), u"Nothing is selected"_s);

        type_line(panel, u"box 10 10 10"_s);
        type_line(panel, u"box 5 5 5"_s);
        document.select_all();
        type_line(panel, u"metal 18K-Rose"_s);
        QCOMPARE(log_of(panel).last(), u"2 objects are now 18k rose gold"_s);
        for (const geometry::Object& object : document.document().model().objects()) {
            QVERIFY(object.role ==
                    core::ObjectRole{core::Metal{.alloy = core::Alloy::Gold18kRose}});
            QCOMPARE(object.revision, 0U);
        }

        // Again: nothing changes, so nothing is pushed; one undo takes back
        // the first.
        type_line(panel, u"metal 18k-rose"_s);
        QCOMPARE(log_of(panel).last(), u"The 2 objects are already 18k rose gold"_s);
        type_line(panel, u"undo"_s);
        QVERIFY(document.document().model().objects().front().role ==
                core::ObjectRole{core::Plain{}});
        type_line(panel, u"redo"_s);

        type_line(panel, u"metal 18k-green"_s);
        QVERIFY2(
            log_of(panel).last().startsWith(u"No alloy is named '18k-green'; type one of 24k"_s),
            qPrintable(log_of(panel).last()));
        QCOMPARE(log_of(panel).at(log_of(panel).size() - 2).indexOf(u'^'), 8);

        type_line(panel, u"metal none"_s);
        QCOMPARE(log_of(panel).last(), u"2 objects are now plain"_s);
        QVERIFY(document.document().model().objects().front().role ==
                core::ObjectRole{core::Plain{}});
        type_line(panel, u"undo"_s);  // One step for both.
        for (const geometry::Object& object : document.document().model().objects()) {
            QVERIFY(object.role ==
                    core::ObjectRole{core::Metal{.alloy = core::Alloy::Gold18kRose}});
        }

        QVERIFY(
            document.push(geometry::Edit::set_layer_locked(core::LayerTable::kDefaultLayer, true)));
        type_line(panel, u"metal platinum-950"_s);
        QVERIFY(document.document().model().objects().front().role ==
                core::ObjectRole{core::Metal{.alloy = core::Alloy::Gold18kRose}});
    }

    // A difference's result takes its target's role: a metal plate with a
    // plain cylinder cut out of it is still metal. (A union's and an
    // intersection's, whatever the order: the settings suite.)
    void difference_takes_the_target_role() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto objects = [&document] { return document.document().model().objects(); };
        constexpr core::ObjectRole kSilver{core::Metal{.alloy = core::Alloy::Sterling925}};

        type_line(panel, u"box 20 20 2"_s);
        const geometry::ObjectId plate = objects().front().id;
        QVERIFY(document.push(geometry::Edit::set_metal(plate, core::Alloy::Sterling925)));
        type_line(panel, u"cylinder 10,10,-1 0,0,1 3 4"_s);
        document.set_selection(std::array{plate, objects().back().id});
        type_line(panel, u"difference"_s);
        QVERIFY(wait_for_job(document));
        QCOMPARE(log_of(panel).last(), u"Took 1 tool from the target"_s);
        QCOMPARE(objects().size(), 1U);
        QVERIFY(objects().front().role == kSilver);
    }

    // A gem keeps the shape of its cut and is never metal (ADR022): every
    // command that would change a shape or a role refuses a selection that
    // holds one, naming it, before it computes anything.
    void shape_and_role_commands_refuse_a_gem() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto gem = core::Gem::make(core::Cut::RoundBrilliant,
                                         core::GemSize::diameter(core::Millimetres{6.5}).value(),
                                         core::GemMaterial::Diamond, core::Frame::world());
        QVERIFY(gem.has_value());
        auto added =
            geometry::Edit::add_gem("Round 6.50 mm Diamond", core::LayerTable::kDefaultLayer, *gem,
                                    core::Millimetres{0.05});
        QVERIFY(added.has_value());
        QVERIFY(document.push(*std::move(added)));
        type_line(panel, u"box 2 2 2"_s);
        const auto model = [&document] { return document.document().model().objects(); };
        const geometry::ObjectId stone = model().front().id;
        const geometry::ObjectId box = model().back().id;
        const QString refused =
            u"'Round 6.50 mm Diamond' is a gem, which keeps the shape of its cut and is never "
            "metal: deselect it first"_s;

        for (const QString& line : {u"union"_s, u"difference"_s, u"intersection"_s}) {
            document.set_selection(std::array{box, stone});
            type_line(panel, line);
            QCOMPARE(log_of(panel).last(), refused);
        }
        document.set_selection(std::array{stone});
        for (const QString& line : {u"fillet 0.1"_s, u"chamfer 0.1"_s, u"metal 18k-yellow"_s}) {
            type_line(panel, line);
            QCOMPARE(log_of(panel).last(), refused);
            QVERIFY(!panel.waiting());
        }
        QCOMPARE(model().size(), 2U);
        QVERIFY(std::holds_alternative<core::Gem>(model().front().role));
        QCOMPARE(model().front().revision, 0U);
    }

    // `gem` checks its cut, size and material, then asks for points on
    // surfaces. A typed point takes a round brilliant there, table up along
    // world +Z, named for its cut, size and material, on a Gems layer made
    // in the same step when the document has none: one undo takes back
    // both, and cancels the wait. A second gem reuses the layer, takes its
    // depth below the point and its angle, and the log gives each one's
    // estimated weight.
    void gem_adds_a_stone_on_the_gems_layer() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto carats = [](const geometry::Object& object) {
            return QLocale().toString(
                core::estimate_carat(std::get<core::Gem>(object.role)).value(), 'f', 3);
        };
        const auto model = [&document] { return document.document().model().objects(); };
        const auto gems_layer = [&document] {
            return document.document().layers().id_of(kGemsLayer);
        };

        type_line(panel, u"gem round 1.5"_s);
        QVERIFY(panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Point on surface; Enter or Esc to finish:"_s);
        QCOMPARE(input_of(panel).placeholderText(), u"Point on surface; Enter or Esc to finish:"_s);
        type_line(panel, u"2,3,1"_s);
        QVERIFY(panel.waiting());
        QCOMPARE(model().size(), 1U);
        const geometry::Object& first = model().front();
        QCOMPARE(first.name, std::string{"Round 1.50 mm Diamond"});
        QCOMPARE(log_of(panel).last(), u"Added Round 1.50 mm Diamond, %1 ct"_s.arg(carats(first)));
        const auto* gem = std::get_if<core::Gem>(&first.role);
        QVERIFY(gem != nullptr);
        QCOMPARE(gem->cut(), core::Cut::RoundBrilliant);
        QCOMPARE(gem->material(), core::GemMaterial::Diamond);
        QVERIFY(is_at(gem->frame().origin(), 2.0, 3.0, 1.0));
        QVERIFY(is_at(gem->frame().z(), 0.0, 0.0, 1.0));
        QVERIFY(gems_layer().has_value());
        QCOMPARE(first.layer, *gems_layer());
        const auto layer = document.document().layers().layer(*gems_layer());
        QVERIFY(layer.has_value());
        QVERIFY(layer->get().colour == kGemsLayerColour);

        document.undo();
        QVERIFY(!panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Cancelled: the document changed"_s);
        QVERIFY(model().empty());
        QVERIFY(!gems_layer().has_value());
        document.redo();
        const std::size_t layer_count = document.document().layers().layers().size();

        type_line(panel, u"gem round 6.5 ruby 0.4 90"_s);
        type_line(panel, u"0,0,0"_s);
        QCOMPARE(model().size(), 2U);
        const geometry::Object& second = model().back();
        QCOMPARE(second.name, std::string{"Round 6.50 mm Ruby"});
        QCOMPARE(second.layer, *gems_layer());
        QCOMPARE(document.document().layers().layers().size(), layer_count);
        QCOMPARE(log_of(panel).last(), u"Added Round 6.50 mm Ruby, %1 ct"_s.arg(carats(second)));
        const core::Frame& placed = std::get<core::Gem>(second.role).frame();
        QVERIFY(is_at(placed.origin(), 0.0, 0.0, -0.4));
        QVERIFY(is_at(placed.x(), 0.0, 1.0, 0.0));
        // Enter on an empty line ends the run, and keeps what it placed.
        type_line(panel, QString{});
        QVERIFY(!panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Finished: 1 placed"_s);
        QCOMPARE(model().size(), 2U);
    }

    // A fancy cut takes a length and a width, or one size as its length and
    // the width its standard ratio gives; the name says both.
    void gem_adds_a_fancy_cut() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto last_gem = [&document] {
            return std::get<core::Gem>(document.document().model().objects().back().role);
        };

        type_line(panel, u"gem oval 7x5"_s);
        type_line(panel, u"0,0,0"_s);
        type_line(panel, QString{});
        QCOMPARE(document.document().model().objects().back().name,
                 std::string{"Oval 7.00 x 5.00 mm Diamond"});
        QCOMPARE(last_gem().cut(), core::Cut::Oval);

        type_line(panel, u"gem heart 6 ruby"_s);
        type_line(panel, u"0,0,0"_s);
        type_line(panel, QString{});
        QCOMPARE(document.document().model().objects().back().name,
                 std::string{"Heart 6.00 x 6.00 mm Ruby"});

        type_line(panel, u"gem marquise 8"_s);
        type_line(panel, u"0,0,0"_s);
        type_line(panel, QString{});
        QCOMPARE(last_gem().size().width().value(), 4.0);

        // A step cut and a cabochon, the library's last two families.
        type_line(panel, u"gem emerald 7"_s);
        type_line(panel, u"0,0,0"_s);
        type_line(panel, QString{});
        QCOMPARE(last_gem().cut(), core::Cut::Emerald);
        QCOMPARE(last_gem().size().width().value(), 5.0);
        type_line(panel, u"gem round-cabochon 8 quartz"_s);
        type_line(panel, u"0,0,0"_s);
        type_line(panel, QString{});
        QCOMPARE(document.document().model().objects().back().name,
                 std::string{"Round cabochon 8.00 mm Quartz"});
        QCOMPARE(document.document().model().objects().size(), 5U);
    }

    // `cutter` on three gems adds three plain solids, each named for its
    // gem, on a Cutters layer made in the same step: one undo takes back
    // all of it. A selection with anything but gems in it is refused,
    // naming what is not a gem, and adds nothing.
    void cutter_adds_one_per_selected_gem() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto model = [&document] { return document.document().model().objects(); };
        const auto cutters_layer = [&document] {
            return document.document().layers().id_of(kCuttersLayer);
        };
        for (const QString& line :
             {u"gem round 1.5"_s, u"gem emerald 7"_s, u"gem oval-cabochon 8x6"_s}) {
            type_line(panel, line);
            type_line(panel, u"0,0,0"_s);
            type_line(panel, QString{});
        }
        QCOMPARE(model().size(), 3U);
        const std::array stones{model()[0].id, model()[1].id, model()[2].id};
        const std::size_t layer_count = document.document().layers().layers().size();

        type_line(panel, u"box 2 2 2"_s);
        document.set_selection(std::array{stones.at(0), model().back().id});
        type_line(panel, u"cutter"_s);
        QCOMPARE(log_of(panel).last(),
                 u"'Box' is not a gem: select only gems to make their cutters"_s);
        QCOMPARE(model().size(), 4U);
        QVERIFY(!cutters_layer().has_value());
        document.undo();  // The box.

        document.set_selection(stones);
        type_line(panel, u"cutter"_s);
        QVERIFY(wait_for_job(document));
        QCOMPARE(log_of(panel).last(), u"Added 3 cutters"_s);
        QCOMPARE(model().size(), 6U);
        QVERIFY(cutters_layer().has_value());
        QCOMPARE(document.document().layers().layers().size(), layer_count + 1);
        const auto layer = document.document().layers().layer(*cutters_layer());
        QVERIFY(layer.has_value());
        QVERIFY(layer->get().colour == kCuttersLayerColour);
        for (std::size_t at = 0; at < stones.size(); ++at) {
            const geometry::Object& cutter = model()[3 + at];
            QCOMPARE(cutter.name, "Cutter — " + model()[at].name);
            QCOMPARE(cutter.layer, *cutters_layer());
            QVERIFY(cutter.role == core::ObjectRole{core::Plain{}});
            QVERIFY(geometry::is_solids(cutter.shape));
        }

        document.undo();
        QCOMPARE(model().size(), 3U);
        QVERIFY(!cutters_layer().has_value());
    }

    // `ring shank us 7 comfort 3 1.8` adds one solid, whose inside is US
    // 7's: the surface nearest a point in the finger's hole lies half US 7's
    // diameter from the finger's axis. A top width and thickness taper it.
    void ring_shank_adds_one_solid_of_the_size() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto model = [&document] { return document.document().model().objects(); };

        type_line(panel, u"ring shank us 7 comfort 3 1.8"_s);
        QCOMPARE(log_of(panel).last(), u"Added a US 7 comfort shank, 3 × 1.8 mm"_s);
        QCOMPARE(model().size(), 1U);
        const geometry::Object& shank = model().front();
        QCOMPARE(shank.name, std::string{"Shank"});
        QVERIFY(geometry::is_solids(shank.shape));
        const auto inside = geometry::surface_frame(shank.shape, {.x = 0.0, .y = 0.0, .z = -1.0},
                                                    {.x = 0.0, .y = 0.0, .z = 1.0});
        QVERIFY(inside.has_value());
        const double radius =
            core::RingSize::from_us(core::UsRingSize::from_number(7.0).value()).diameter().value() /
            2.0;
        constexpr double kNear = 1e-6;
        QVERIFY(std::abs(std::hypot(inside->point.x, inside->point.z) - radius) < kNear);
        QVERIFY(std::abs(inside->point.y) < kNear);

        type_line(panel, u"ring shank uk N1/2 half-round 2.5 1.6 5 2.2"_s);
        QCOMPARE(log_of(panel).last(),
                 u"Added a UK N1/2 half-round shank, 2.5 × 1.6 mm at the "
                 u"bottom, 5 × 2.2 mm at the top"_s);
        QCOMPARE(model().size(), 2U);
        QVERIFY(geometry::is_solids(model().back().shape));
        QVERIFY(!model().back().mesh.triangles.empty());
    }

    // `ring rail` adds the circle inside a ring of the size, and `ring
    // profile` a profile's closed curve: curves, with edges and no faces.
    void ring_rail_and_profile_are_curves() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        type_line(panel, u"ring rail iso 54"_s);
        QCOMPARE(log_of(panel).last(),
                 u"Added the rail of ISO 54: 17.19 mm across, 54.00 mm round"_s);
        type_line(panel, u"ring profile flat-comfort 3 1.8"_s);
        QCOMPARE(log_of(panel).last(), u"Added a flat-comfort profile, 3 × 1.8 mm"_s);
        const auto objects = document.document().model().objects();
        QCOMPARE(objects.size(), 2U);
        QCOMPARE(objects[0].name, std::string{"Ring rail"});
        QCOMPARE(objects[1].name, std::string{"Profile"});
        for (const geometry::Object& curve : objects) {
            QVERIFY(!geometry::is_solids(curve.shape));
            QVERIFY(curve.mesh.triangles.empty());
            QVERIFY(!curve.edges.edges.empty());
        }
    }

    // A ring command refuses a scale, a size, a kind or a band it cannot
    // make, under the word at fault, and adds nothing.
    void ring_commands_refuse_what_they_cannot_make() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto refused = [&panel](const QString& line, qsizetype column,
                                      const QString& message) {
            type_line(panel, line);
            const QStringList log = log_of(panel);
            QCOMPARE(log.last(), message);
            QCOMPARE(log.at(log.size() - 2), QString(column + 1, u' ') + u'^');
        };
        refused(u"ring rail eu 54"_s, 11,
                u"No ring size scale is named 'eu'; type us, uk, iso or jp"_s);
        refused(u"ring rail jp 13.5"_s, 14, u"Japanese sizes are whole numbers, such as 14"_s);
        refused(u"ring rail us 17"_s, 14, u"US sizes run from 0 to 16"_s);
        refused(u"ring rail uk 7"_s, 14, u"'7' is no UK size; type one such as N or N1/2"_s);
        refused(u"ring profile oval 3 1.8"_s, 14,
                u"No profile is named 'oval'; type one of half-round, comfort, flat, "
                u"flat-comfort, knife-edge, court"_s);
        refused(u"ring shank us 7 flat 3 1.8 30"_s, 28, u"A band is 1 to 20 mm wide"_s);
        refused(u"ring shank us 7 flat 3 1.8 3 7"_s, 30,
                u"A band is 0.5 to 10 mm thick, and at most twice as thick as it is wide"_s);
        // A top width that makes the bottom's thickness too much for the top:
        // refused under the top width, not the bottom's thickness, which is fine.
        refused(u"ring shank us 7 flat 3 4 1.5"_s, 26,
                u"A band is 0.5 to 10 mm thick, and at most twice as thick as it is wide"_s);
        QVERIFY(document.document().model().objects().empty());
    }

    // A refused `gem` says why under the word it refuses, adds nothing and
    // asks for no point.
    void gem_refuses_what_it_cannot_make() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto refused = [&panel](const QString& line, int column, const QString& reason) {
            type_line(panel, line);
            const QStringList lines = log_of(panel);
            QCOMPARE(lines.at(lines.size() - 2), QString(column + 2, u' ') + u'^');
            QVERIFY2(lines.last().startsWith(reason), qPrintable(lines.last()));
            QVERIFY(!panel.waiting());
        };

        refused(u"gem kite 1.5"_s, 4, u"No cut is named 'kite'; type one of round, oval"_s);
        refused(u"gem round big"_s, 10, u"Type the size in millimetres"_s);
        refused(u"gem round 40"_s, 10, u"A gem is 0.5 to 30 mm across"_s);
        refused(u"gem round 7x5"_s, 10, u"The round cut has one diameter"_s);
        refused(u"gem round-cabochon 7x5"_s, 19, u"The round cabochon cut has one diameter"_s);
        refused(u"gem asscher 7x5"_s, 12,
                u"The asscher cut is at most 1.05 times as long as it is wide"_s);
        refused(u"gem pear 10x5"_s, 9,
                u"The pear cut is at most 1.8 times as long as it is wide"_s);
        refused(u"gem marquise 0.9"_s, 13,
                u"The marquise cut is 2 times as long as it is wide, and no gem is under 0.5 mm"_s);
        refused(u"gem oval-cabochon 0.6"_s, 18,
                u"The oval cabochon cut is 1.33 times as long as it is wide"_s);
        refused(u"gem round 1.5 opal"_s, 14,
                u"No gem material is named 'opal'; type one of diamond, moissanite"_s);
        QVERIFY(document.document().model().objects().empty());
        QVERIFY(!document.document().can_undo());
    }

    // A click on a sphere sets a gem on it: the kernel's point, on the
    // sphere to far better than the display mesh, and its table along the
    // radius there; the depth sinks the girdle along it. A click that meets
    // no face places nothing, and the wait goes on.
    void gem_sits_on_a_clicked_sphere() {
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        constexpr double kRadius = 5.0;
        type_line(panel, u"sphere 0,0,0 5"_s);
        QCOMPARE(document.document().model().objects().size(), 1U);
        const auto norm = [](const core::Point3& point) {
            return std::hypot(point.x, point.y, point.z);
        };

        type_line(panel, u"gem round 1"_s);
        QVERIFY(panel.take_click(top_click(1.5F, 2.0F)));
        QCOMPARE(document.document().model().objects().size(), 2U);
        const core::Frame first =
            std::get<core::Gem>(document.document().model().objects().back().role).frame();
        const core::Point3& origin = first.origin();
        QVERIFY2(std::abs(norm(origin) - kRadius) < 1e-6,
                 qPrintable(QString::number(norm(origin))));
        QVERIFY(is_at(first.z(), origin.x / kRadius, origin.y / kRadius, origin.z / kRadius, 1e-6));
        QVERIFY(origin.z > 0.0);  // On the side the click saw.

        QVERIFY(panel.take_click(top_click(20.0F, 20.0F)));
        QCOMPARE(log_of(panel).last(),
                 u"No surface is there: click the faces of an object, or type a point"_s);
        QCOMPARE(document.document().model().objects().size(), 2U);
        QVERIFY(panel.waiting());
        type_line(panel, QString{});

        type_line(panel, u"gem round 1 diamond 0.3"_s);
        QVERIFY(panel.take_click(top_click(-1.0F, 0.5F)));
        const core::Frame sunk =
            std::get<core::Gem>(document.document().model().objects().back().role).frame();
        QVERIFY2(std::abs(norm(sunk.origin()) - (kRadius - 0.3)) < 1e-6,
                 qPrintable(QString::number(norm(sunk.origin()))));
    }

    // Two quick clicks are two gems: in this wait the second click of a
    // double-click is a click, nothing is taken back and no view is
    // maximised. Hovering marks the face under the cursor and draws its
    // normal; Esc ends the run, the gems kept.
    void two_quick_clicks_place_two_gems() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        Viewport& top = scene.top();
        type_line(panel, u"select none"_s);
        const std::size_t before = scene.document.document().model().objects().size();

        type_line(panel, u"gem round 1"_s);
        const QPoint at = pixel_of(top, 3.0F, 7.0F, 10.0F);
        QMouseEvent move(QEvent::MouseMove, QPointF(at), top.mapToGlobal(QPointF(at)), Qt::NoButton,
                         Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&top, &move);
        QCOMPARE(top.overlay_lines(), 1U);
        const auto* label = top.findChild<QLabel*>(u"snap_label"_s);
        QVERIFY(label != nullptr);
        QTRY_VERIFY(label->isVisible());
        QCOMPARE(label->text(), u"Box"_s);

        QTest::mouseClick(&top, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseDClick(&top, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseRelease(&top, Qt::LeftButton, Qt::NoModifier, at);
        const auto objects = scene.document.document().model().objects();
        QCOMPARE(objects.size(), before + 2);
        QCOMPARE(scene.window.viewports().maximised(), std::nullopt);
        for (const geometry::Object& placed : objects.last(2)) {
            const core::Frame& frame = std::get<core::Gem>(placed.role).frame();
            QVERIFY(std::abs(frame.origin().z - 10.0) < 1e-9);
            QVERIFY(is_at(frame.z(), 0.0, 0.0, 1.0));
        }
        QVERIFY(panel.waiting());

        QTest::keyClick(&input_of(panel), Qt::Key_Escape);
        QVERIFY(!panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Finished: 2 placed"_s);
        QCOMPARE(scene.document.document().model().objects().size(), before + 2);
        QCOMPARE(top.overlay_lines(), 0U);
        // Out of the wait, a double-click is a double-click again.
        QTest::mouseClick(&top, Qt::LeftButton, Qt::NoModifier, at);
        QTest::mouseDClick(&top, Qt::LeftButton, Qt::NoModifier, at);
        QCOMPARE(scene.window.viewports().maximised(), core::StandardView::Top);
    }

    // The gumball stays away for the whole surface wait: a gem placed
    // changes the model, and that must not bring it back while clicks
    // still mean points on a surface.
    void gumball_stays_away_while_gems_are_placed() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        Viewport& top = scene.top();
        QVERIFY(top.gumball().has_value());

        type_line(panel, u"gem round 1"_s);
        QVERIFY(!top.gumball().has_value());
        QTest::mouseClick(&top, Qt::LeftButton, Qt::NoModifier, pixel_of(top, 3.0F, 7.0F, 10.0F));
        QVERIFY(log_of(panel).last().startsWith(u"Added Round 1.00 mm Diamond"_s));
        QVERIFY(!top.gumball().has_value());

        QTest::keyClick(&input_of(panel), Qt::Key_Escape);
        QCOMPARE(log_of(panel).last(), u"Finished: 1 placed"_s);
        QVERIFY(top.gumball().has_value());
    }

    // Placing a metal object moves its shape and keeps its alloy.
    void move_keeps_the_metal() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        type_line(panel, u"box 10 10 10"_s);
        const geometry::ObjectId box = document.document().model().objects().front().id;
        QVERIFY(document.push(geometry::Edit::set_metal(box, core::Alloy::Platinum950)));
        document.set_selection(std::array{box});
        type_line(panel, u"move 5,0,0"_s);
        QCOMPARE(log_of(panel).last(), u"Moved 1 object"_s);
        const geometry::Object& moved = document.document().model().objects().front();
        QVERIFY(moved.revision != 0U);
        QVERIFY(moved.role == core::ObjectRole{core::Metal{.alloy = core::Alloy::Platinum950}});
    }

    // A fillet makes the solid again in place: its alloy stays.
    void fillet_keeps_the_metal() {
        CubeToRound scene;
        QVERIFY(scene.open());
        constexpr core::ObjectRole kGold{core::Metal{.alloy = core::Alloy::Gold14kWhite}};
        QVERIFY(
            scene.document.push(geometry::Edit::set_metal(scene.cube, core::Alloy::Gold14kWhite)));
        scene.document.set_selection(std::array{scene.cube});
        type_line(*scene.panel, u"fillet 1"_s);
        scene.click(10, 5, QPoint(3, 0));
        QTest::keyClick(&input_of(*scene.panel), Qt::Key_Return);
        QCOMPARE(log_of(*scene.panel).last(), u"Filleted 1 edge"_s);
        QVERIFY(scene.document.document().model().objects().front().role == kGold);
    }

    // What the geometry refuses is logged, and nothing is added.
    void refused_shape_is_reported() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);

        type_line(panel, u"torus 0,0 0,0,1 1 2"_s);
        QVERIFY2(log_of(panel).last().contains(u"minor radius"_s),
                 qPrintable(log_of(panel).last()));
        type_line(panel, u"line 1,1 1,1"_s);
        QVERIFY2(log_of(panel).last().contains(u"same point"_s), qPrintable(log_of(panel).last()));
        QVERIFY(document.document().model().objects().empty());
        QVERIFY(!document.document().can_undo());
    }

    // `fillet 1` waits for edges: a click near the cube's right side in the
    // Top view picks an edge there, drawn over the scene, without touching
    // the selection; a second click lets it go, a third picks it again, and
    // one far from every edge picks nothing. Enter rounds it in place, as
    // one undo step.
    void fillet_rounds_the_edges_picked_in_a_view() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        Viewport& top = scene.top();

        type_line(panel, u"fillet 1"_s);
        QVERIFY(panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Select edges to fillet; Enter to finish, Esc to cancel"_s);

        scene.click(10, 5, QPoint(3, 0));
        QCOMPARE(panel.picked_edges().size(), 1U);
        QCOMPARE(top.overlay_lines(), 1U);
        QCOMPARE(scene.document.selection().ids().size(), 1U);
        scene.click(10, 5, QPoint(3, 0));
        QVERIFY(panel.picked_edges().empty());
        QCOMPARE(top.overlay_lines(), 0U);
        scene.click(10, 5, QPoint(3, 0));
        scene.click(5, 5);
        QCOMPARE(log_of(panel).last(), u"No edge of the solid is there"_s);
        QCOMPARE(panel.picked_edges().size(), 1U);

        QTest::keyClick(&input_of(panel), Qt::Key_Return);
        QVERIFY(!panel.waiting());
        QCOMPARE(top.overlay_lines(), 0U);
        QCOMPARE(log_of(panel).last(), u"Filleted 1 edge"_s);
        QCOMPARE(scene.document.document().model().objects().size(), 1U);
        QVERIFY(scene.document.document().model().objects().front().id == scene.cube);
        const double rounded = 1000.0 - ((1.0 - (std::numbers::pi / 4.0)) * 10.0);
        QVERIFY2(std::abs(scene.volume() - rounded) < 1e-6,
                 qPrintable(QString::number(scene.volume())));
        QCOMPARE(scene.document.selection().ids().size(), 1U);

        type_line(panel, u"undo"_s);
        QVERIFY(std::abs(scene.volume() - 1000.0) < 1e-6);
        QCOMPARE(scene.document.document().model().objects().size(), 1U);
    }

    // Esc leaves the document as it was: nothing pushed, so redo is still
    // there; and so does Enter with no edge picked. A typed line runs
    // nothing while the command waits, and a change to the selection
    // cancels it.
    void chamfer_cancels_and_refuses() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        type_line(panel, u"box 1 1 1"_s);
        type_line(panel, u"undo"_s);
        QVERIFY(scene.document.document().can_redo());
        scene.document.set_selection(std::array{scene.cube});

        type_line(panel, u"chamfer 1"_s);
        QVERIFY(panel.waiting());
        scene.click(10, 5, QPoint(3, 0));
        QCOMPARE(panel.picked_edges().size(), 1U);
        type_line(panel, u"box 2 2 2"_s);
        QVERIFY(panel.waiting());
        QCOMPARE(scene.document.document().model().objects().size(), 1U);
        QTest::keyClick(&input_of(panel), Qt::Key_Escape);
        QVERIFY(!panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Cancelled"_s);
        QCOMPARE(scene.top().overlay_lines(), 0U);
        QVERIFY(scene.document.document().can_redo());
        QVERIFY(std::abs(scene.volume() - 1000.0) < 1e-6);
        QCOMPARE(scene.document.selection().ids().size(), 1U);

        type_line(panel, u"chamfer 1"_s);
        QTest::keyClick(&input_of(panel), Qt::Key_Return);
        QCOMPARE(log_of(panel).last(), u"No edge was picked: nothing changed"_s);
        QVERIFY(scene.document.document().can_redo());

        type_line(panel, u"chamfer 1"_s);
        scene.click(10, 5, QPoint(3, 0));
        // The first click of a double-click is taken back.
        QVERIFY(panel.withdraw_click());
        QVERIFY(panel.picked_edges().empty());
        scene.document.select_none();
        QVERIFY(!panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Cancelled: the selection changed"_s);
        QVERIFY(!panel.withdraw_click());

        type_line(panel, u"fillet 1"_s);
        QVERIFY(!panel.waiting());
        QVERIFY2(log_of(panel).last().contains(u"Select one solid to fillet"_s),
                 qPrintable(log_of(panel).last()));
    }

    // Seen from the top, each side of the cube is two edges on one screen
    // line, its top edge and its bottom one: a click near a side picks the
    // top edge, the one nearer the eye, whichever the kernel numbers first.
    void click_picks_the_edge_nearer_the_eye() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        type_line(panel, u"fillet 1"_s);
        // Each side's middle, and a nudge away from the cube on the screen,
        // where y grows down.
        const std::array<std::pair<std::array<float, 2>, QPoint>, 4> sides{{
            {{10.0F, 5.0F}, QPoint(3, 0)},
            {{0.0F, 5.0F}, QPoint(-3, 0)},
            {{5.0F, 10.0F}, QPoint(0, -3)},
            {{5.0F, 0.0F}, QPoint(0, 3)},
        }};
        const auto& edges = scene.document.document().model().objects().front().edges.edges;
        for (const auto& [at, nudge] : sides) {
            scene.click(at[0], at[1], nudge);
            QVERIFY(!panel.picked_edges().empty());
            const core::Polyline& picked = edges.at(panel.picked_edges().back().value());
            for (const core::Point3& point : picked.points) {
                QVERIFY2(std::abs(point.z - 10.0) < 1e-6, qPrintable(QString::number(point.z)));
            }
        }
        QCOMPARE(panel.picked_edges().size(), 4U);
    }

    // In the Perspective view a back edge of the cube shows through its
    // front faces on the screen, but a click there does not pick it: a face
    // hides it.
    void hidden_edge_is_not_picked() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        Viewport& view = scene.window.viewports().viewport(core::StandardView::Perspective);
        scene.window.viewports().zoom_extents();
        static_cast<void>(view.grabFramebuffer());  // The fit waits for a paint.
        if (!view.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        // An edge whose middle lies behind a face, seen along the ray
        // through where it is drawn.
        const geometry::Object& cube = scene.document.document().model().objects().front();
        const float aspect = static_cast<float>(view.width()) / static_cast<float>(view.height());
        const core::Mat4 to_clip = view.camera().projection(aspect) * view.camera().view();
        std::optional<std::pair<std::uint32_t, core::Vec3>> hidden;
        for (std::size_t index = 0; index < cube.edges.edges.size() && !hidden; ++index) {
            const auto& points = cube.edges.edges[index].points;
            if (points.size() < 2) {
                continue;
            }
            // The cube's edges are straight: their middle is halfway.
            const core::Vec3 at{
                .x = static_cast<float>((points.front().x + points.back().x) / 2.0),
                .y = static_cast<float>((points.front().y + points.back().y) / 2.0),
                .z = static_cast<float>((points.front().z + points.back().z) / 2.0)};
            const core::Vec3 ndc = core::transform_point(to_clip, at);
            const core::Ray ray = view.camera().ray_at(ndc.x, ndc.y, aspect);
            const auto hit = core::pick_mesh(ray, cube.mesh);
            if (hit && core::dot(at - ray.origin, ray.direction) > *hit + 1.0F) {
                hidden.emplace(static_cast<std::uint32_t>(index), at);
            }
        }
        QVERIFY(hidden.has_value());

        type_line(panel, u"fillet 1"_s);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                          pixel_of(view, hidden->second.x, hidden->second.y, hidden->second.z));
        for (const geometry::EdgeId id : panel.picked_edges()) {
            QVERIFY(id.value() != hidden->first);
        }
    }

    // A click on a face, two pixels in from a visible edge of it, picks
    // that edge: a face the click meets hides only what lies behind it.
    void visible_edge_is_picked_from_a_face() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        Viewport& view = scene.window.viewports().viewport(core::StandardView::Perspective);
        scene.window.viewports().zoom_extents();
        static_cast<void>(view.grabFramebuffer());  // The fit waits for a paint.
        if (!view.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        const geometry::Object& cube = scene.document.document().model().objects().front();
        const float aspect = static_cast<float>(view.width()) / static_cast<float>(view.height());
        const core::Mat4 to_clip = view.camera().projection(aspect) * view.camera().view();
        const auto ray_through = [&](QPoint pixel) {
            const float ndc_x =
                (2.0F * static_cast<float>(pixel.x()) / static_cast<float>(view.width())) - 1.0F;
            const float ndc_y =
                1.0F - (2.0F * static_cast<float>(pixel.y()) / static_cast<float>(view.height()));
            return view.camera().ray_at(ndc_x, ndc_y, aspect);
        };
        const QPoint centre = pixel_of(view, 5.0F, 5.0F, 5.0F);
        // A visible edge, and a pixel two in from its middle toward the
        // cube's centre on the screen, where the ray meets a face.
        std::optional<std::pair<std::uint32_t, QPoint>> visible;
        for (std::size_t index = 0; index < cube.edges.edges.size() && !visible; ++index) {
            const auto& points = cube.edges.edges[index].points;
            if (points.size() < 2) {
                continue;
            }
            // The cube's edges are straight: their middle is halfway.
            const core::Vec3 at{
                .x = static_cast<float>((points.front().x + points.back().x) / 2.0),
                .y = static_cast<float>((points.front().y + points.back().y) / 2.0),
                .z = static_cast<float>((points.front().z + points.back().z) / 2.0)};
            const core::Vec3 ndc = core::transform_point(to_clip, at);
            const core::Ray ray = view.camera().ray_at(ndc.x, ndc.y, aspect);
            const auto hit = core::pick_mesh(ray, cube.mesh);
            if (!hit || std::abs(core::dot(at - ray.origin, ray.direction) - *hit) > 0.01F) {
                continue;  // Hidden, or on the outline with no face to meet.
            }
            const QPoint on_edge = pixel_of(view, at.x, at.y, at.z);
            const QPoint inward = centre - on_edge;
            const double length = std::hypot(inward.x(), inward.y());
            const QPoint click =
                on_edge + QPoint(static_cast<int>(std::lround(2.0 * inward.x() / length)),
                                 static_cast<int>(std::lround(2.0 * inward.y() / length)));
            if (core::pick_mesh(ray_through(click), cube.mesh)) {
                visible.emplace(static_cast<std::uint32_t>(index), click);
            }
        }
        QVERIFY(visible.has_value());

        type_line(panel, u"fillet 1"_s);
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, visible->second);
        QCOMPARE(panel.picked_edges().size(), 1U);
        QCOMPARE(panel.picked_edges().front().value(), visible->first);
    }

    // A cylinder's top circle, seen edge-on in the Front view, is one screen
    // line for its near half and its far half. A click just below it, on
    // the side face, picks it: its near half is in front of that face.
    void edge_on_circle_is_picked_from_its_face() {
        DocumentController document;
        MainWindow window(document);
        window.resize(1000, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        type_line(*panel, u"cylinder 0,0,0 0,0,1 5 10"_s);
        const geometry::Object& cylinder = document.document().model().objects().front();
        document.set_selection(std::array{cylinder.id});
        Viewport& front = window.viewports().viewport(core::StandardView::Front);
        window.viewports().zoom_extents();
        static_cast<void>(front.grabFramebuffer());  // The fit waits for a paint.
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }

        type_line(*panel, u"fillet 1"_s);
        // Below the top on the screen is down the side face.
        QTest::mouseClick(&front, Qt::LeftButton, Qt::NoModifier,
                          pixel_of(front, -3.3F, 0.0F, 10.0F) + QPoint(0, 2));
        QCOMPARE(panel->picked_edges().size(), 1U);
        const auto& points = cylinder.edges.edges.at(panel->picked_edges().front().value()).points;
        for (const core::Point3& point : points) {
            QVERIFY2(std::abs(point.z - 10.0) < 1e-6, qPrintable(QString::number(point.z)));
        }
    }

    // A size that can never work is refused before any edge is picked, and
    // so is an object that is not a solid.
    void size_and_solid_are_checked_before_picking() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        type_line(panel, u"fillet 0"_s);
        QVERIFY(!panel.waiting());
        QVERIFY2(log_of(panel).last().contains(u"radius must be from"_s),
                 qPrintable(log_of(panel).last()));
        type_line(panel, u"chamfer 2000"_s);
        QVERIFY(!panel.waiting());
        QVERIFY2(log_of(panel).last().contains(u"distance must be from"_s),
                 qPrintable(log_of(panel).last()));

        type_line(panel, u"circle 30,0 5"_s);
        scene.document.set_selection(
            std::array{scene.document.document().model().objects().back().id});
        type_line(panel, u"fillet 1"_s);
        QVERIFY(!panel.waiting());
        QVERIFY2(log_of(panel).last().contains(u"not a solid"_s), qPrintable(log_of(panel).last()));
    }

    // A radius the faces beside an edge cannot take is refused at Enter,
    // and the command keeps waiting with its picks, so one let go is
    // enough to try again.
    void refused_fillet_keeps_the_picks() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        type_line(panel, u"fillet 11"_s);
        scene.click(10, 5, QPoint(3, 0));
        QCOMPARE(panel.picked_edges().size(), 1U);
        QTest::keyClick(&input_of(panel), Qt::Key_Return);
        QVERIFY(panel.waiting());
        QVERIFY2(log_of(panel).last().contains(u"the edges stay picked"_s),
                 qPrintable(log_of(panel).last()));
        QCOMPARE(panel.picked_edges().size(), 1U);
        QCOMPARE(scene.top().overlay_lines(), 1U);
        QVERIFY(std::abs(scene.volume() - 1000.0) < 1e-6);
        QTest::keyClick(&input_of(panel), Qt::Key_Escape);
        QVERIFY(!panel.waiting());
    }

    // Zoom extents covers a curve, which has edges and no faces: the Top
    // view fits on the circle's centre, away from the origin.
    void zoom_extents_covers_a_curve() {
        DocumentController document;
        MainWindow window(document);
        window.resize(1000, 700);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);

        type_line(*panel, u"circle 10,20 5"_s);
        type_line(*panel, u"zoom extents"_s);
        Viewport& top = window.viewports().viewport(core::StandardView::Top);
        static_cast<void>(top.grabFramebuffer());  // The fit waits for a paint.
        if (!top.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        const core::Vec3 target = top.camera().target();
        QVERIFY2(std::abs(target.x - 10.0F) < 0.01F && std::abs(target.y - 20.0F) < 0.01F,
                 qPrintable(u"target %1, %2"_s.arg(static_cast<double>(target.x))
                                .arg(static_cast<double>(target.y))));
    }

    // `circle` with no arguments asks for its centre; a click three pixels
    // from the cube's top corner in the Top view snaps to that corner (End),
    // which the view marks under the cursor first. The radius is typed.
    void circle_centre_snaps_to_a_corner() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        Viewport& top = scene.top();

        type_line(panel, u"circle"_s);
        QVERIFY(panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Centre point:"_s);
        QCOMPARE(input_of(panel).placeholderText(), u"Centre point:"_s);

        const QPoint near_corner = pixel_of(top, 10.0F, 10.0F, 10.0F) + QPoint(3, 2);
        // Sent to the view, rather than with QTest::mouseMove, which moves
        // the real cursor: on a scaled screen it lands between pixels.
        QMouseEvent move(QEvent::MouseMove, QPointF(near_corner),
                         top.mapToGlobal(QPointF(near_corner)), Qt::NoButton, Qt::NoButton,
                         Qt::NoModifier);
        QCoreApplication::sendEvent(&top, &move);
        const auto* label = top.findChild<QLabel*>(u"snap_label"_s);
        QVERIFY(label != nullptr);
        QTRY_VERIFY(label->isVisible());
        QCOMPARE(label->text(), u"End"_s);

        QTest::mouseClick(&top, Qt::LeftButton, Qt::NoModifier, near_corner);
        QVERIFY(panel.waiting());
        QVERIFY2(log_of(panel).at(log_of(panel).size() - 2).endsWith(u"(End)"_s),
                 qPrintable(log_of(panel).join(u'\n')));
        QCOMPARE(log_of(panel).last(), u"Radius:"_s);
        // A click gives only points.
        scene.click(5, 5);
        QCOMPARE(log_of(panel).last(), u"Type the radius: a click gives only points"_s);

        type_line(panel, u"2"_s);
        QVERIFY(!panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Added a circle of radius 2 mm"_s);
        QVERIFY(!label->isVisible());
        const core::Point3 centre = centre_of(scene.document.document().model().objects().back());
        QVERIFY2(std::abs(centre.x - 10.0) < 1e-9 && std::abs(centre.y - 10.0) < 1e-9 &&
                     std::abs(centre.z - 10.0) < 1e-9,
                 qPrintable(u"%1, %2, %3"_s.arg(centre.x).arg(centre.y).arg(centre.z)));
    }

    // With End off, and Near and Mid too (seen from the top, the corner's
    // upright edge is all one point, its middle included), a click
    // on the corner puts the centre on the Top view's construction plane,
    // under the cursor (within a pixel), at z 0.
    void without_snaps_a_click_is_on_the_plane() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        core::SnapKindSet kinds = core::SnapKindSet::all();
        kinds.set(core::SnapKind::End, false);
        kinds.set(core::SnapKind::Near, false);
        kinds.set(core::SnapKind::Mid, false);
        panel.set_snap_kinds(kinds);

        type_line(panel, u"circle"_s);
        scene.click(10, 10);
        QVERIFY2(!log_of(panel).at(log_of(panel).size() - 2).contains(u'('),
                 qPrintable(log_of(panel).join(u'\n')));
        type_line(panel, u"2"_s);
        const core::Point3 centre = centre_of(scene.document.document().model().objects().back());
        QVERIFY2(
            std::abs(centre.x - 10.0) < 0.25 && std::abs(centre.y - 10.0) < 0.25 && centre.z == 0.0,
            qPrintable(u"%1, %2, %3"_s.arg(centre.x).arg(centre.y).arg(centre.z)));
    }

    // Grid Snap at 0.5 mm: a click on the plane at 3.2, 1.7 puts the
    // circle's centre at 3.0, 1.5, and the log says it snapped to the grid.
    // Off again, the same click lands where it is.
    void grid_snap_rounds_a_click_on_the_plane() {
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        panel.set_grid_snap(core::GridStep::Half);
        type_line(panel, u"circle"_s);
        QVERIFY(panel.take_click(top_click(3.2F, 1.7F)));
        QVERIFY2(log_of(panel).at(log_of(panel).size() - 2).endsWith(u"(Grid)"_s),
                 qPrintable(log_of(panel).join(u'\n')));
        type_line(panel, u"2"_s);
        QVERIFY(is_at(centre_of(document.document().model().objects().back()), 3.0, 1.5, 0.0));

        panel.set_grid_snap(std::nullopt);
        type_line(panel, u"circle"_s);
        QVERIFY(panel.take_click(top_click(3.2F, 1.7F)));
        QVERIFY(!log_of(panel).at(log_of(panel).size() - 2).contains(u'('));
        type_line(panel, u"2"_s);
        QVERIFY(
            is_at(centre_of(document.document().model().objects().back()), 3.2, 1.7, 0.0, 1e-6));
    }

    // An object snap in range wins over Grid Snap and Ortho, and is neither
    // rounded nor squared: the click near the corner of a cube that stands
    // off the grid gives the corner, not a grid point, and not one straight
    // across from the line's first point.
    void object_snap_wins_over_grid_snap_and_ortho() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        type_line(panel, u"move 0.3,0.4,0"_s);
        panel.set_ortho(true);
        type_line(panel, u"line 1,2,0"_s);
        scene.click(10.3F, 10.4F, QPoint(3, 2));
        QVERIFY2(log_of(panel).at(log_of(panel).size() - 2).endsWith(u"(End)"_s),
                 qPrintable(log_of(panel).join(u'\n')));
        const auto [from, to] = ends_of(scene.document.document().model().objects().back());
        QVERIFY(is_at(from, 1.0, 2.0, 0.0));
        QVERIFY(is_at(to, 10.3, 10.4, 10.0));
        panel.set_ortho(false);

        panel.set_grid_snap(core::GridStep::One);
        type_line(panel, u"circle"_s);
        scene.click(10.3F, 10.4F, QPoint(3, 2));
        QVERIFY2(log_of(panel).at(log_of(panel).size() - 2).endsWith(u"(End)"_s),
                 qPrintable(log_of(panel).join(u'\n')));
        type_line(panel, u"2"_s);
        QVERIFY(
            is_at(centre_of(scene.document.document().model().objects().back()), 10.3, 10.4, 10.0));
        panel.set_grid_snap(std::nullopt);
    }

    // Ortho keeps a clicked point on the nearer axis line through the
    // command's last point; with no point yet, a click stays where it is.
    // With Grid Snap on too, the point is rounded first, then kept square:
    // from a typed 0.4, 0.4 a click at 3.2, 0.9 rounds to 3, 1 and ends at
    // 3, 0.4 (ortho first would give 3, 0).
    void ortho_keeps_a_click_square_to_the_last_point() {
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        panel.set_ortho(true);
        type_line(panel, u"line"_s);
        QVERIFY(panel.take_click(top_click(1.0F, 1.5F)));
        QVERIFY(!log_of(panel).at(log_of(panel).size() - 2).contains(u'('));
        QVERIFY(panel.take_click(top_click(4.25F, 2.0F)));
        QVERIFY2(log_of(panel).at(log_of(panel).size() - 2).endsWith(u"(Ortho)"_s),
                 qPrintable(log_of(panel).join(u'\n')));
        auto [from, to] = ends_of(document.document().model().objects().back());
        QVERIFY(is_at(from, 1.0, 1.5, 0.0));
        QVERIFY(is_at(to, 4.25, 1.5, 0.0));

        panel.set_grid_snap(core::GridStep::One);
        type_line(panel, u"line 0.4,0.4,0"_s);
        QVERIFY(panel.take_click(top_click(3.2F, 0.9F)));
        QVERIFY2(log_of(panel).at(log_of(panel).size() - 2).endsWith(u"(Grid, Ortho)"_s),
                 qPrintable(log_of(panel).join(u'\n')));
        std::tie(from, to) = ends_of(document.document().model().objects().back());
        QVERIFY(is_at(to, 3.0, 0.4, 0.0));
    }

    // The status bar's Osnap chip off: the click near the cube's corner
    // lands on the plane, and the kinds' row is greyed; on again, every
    // kind is back as it was.
    void osnap_off_puts_a_click_on_the_plane() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        auto* chip = scene.window.findChild<QToolButton*>(u"status_osnap"_s);
        auto* end = scene.window.findChild<QToolButton*>(u"osnap_end"_s);
        QVERIFY(chip != nullptr && end != nullptr);
        QVERIFY(chip->isChecked());
        chip->click();
        QVERIFY(panel.snap_kinds() == core::SnapKindSet::none());
        QVERIFY(!end->isEnabled());
        QVERIFY(end->isChecked());

        type_line(panel, u"circle"_s);
        scene.click(10, 10, QPoint(3, 2));
        QVERIFY(!log_of(panel).at(log_of(panel).size() - 2).contains(u'('));
        type_line(panel, u"2"_s);
        const core::Point3 centre = centre_of(scene.document.document().model().objects().back());
        QCOMPARE(centre.z, 0.0);

        chip->click();  // Back on, for the tests that follow.
        QVERIFY(panel.snap_kinds() == core::SnapKindSet::all());
        QVERIFY(end->isEnabled());
    }

    // A point typed while the command asks for it is taken as a click
    // would be; a bad one is marked at its column and asked for again.
    void typed_point_answers_the_prompt() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        type_line(panel, u"circle"_s);
        type_line(panel, u"1,x"_s);
        QCOMPARE(log_of(panel).at(log_of(panel).size() - 2), u"    ^"_s);
        QVERIFY(panel.waiting());
        type_line(panel, u"1,2,3"_s);
        QCOMPARE(log_of(panel).last(), u"Radius:"_s);
        QTest::keyClick(&input_of(panel), Qt::Key_Return);
        QCOMPARE(log_of(panel).last(), u"The radius has no default: type it, or Esc to cancel"_s);
        type_line(panel, u"4"_s);
        QVERIFY(!panel.waiting());
        const core::Point3 centre = centre_of(scene.document.document().model().objects().back());
        QCOMPARE(centre.x, 1.0);
        QCOMPARE(centre.y, 2.0);
        QCOMPARE(centre.z, 3.0);
    }

    // Esc cancels a command that waits for a point and pushes nothing: the
    // redo the document had is still there.
    void escape_pushes_nothing() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        type_line(panel, u"box 1 1 1"_s);
        type_line(panel, u"undo"_s);
        QVERIFY(scene.document.document().can_redo());
        scene.document.set_selection(std::array{scene.cube});

        type_line(panel, u"line"_s);
        scene.click(10, 10);
        QCOMPARE(log_of(panel).last(), u"To point:"_s);
        QTest::keyClick(&input_of(panel), Qt::Key_Escape);
        QVERIFY(!panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Cancelled"_s);
        QCOMPARE(scene.document.document().model().objects().size(), 1U);
        QVERIFY(scene.document.document().can_redo());
        QCOMPARE(input_of(panel).placeholderText(), u"Type a command; Tab completes it"_s);
    }

    // A polyline asks for points until Enter, drawing the run so far; the
    // first click of a double-click is taken back, and a click that gives
    // a command its last argument runs it.
    void polyline_takes_points_until_enter() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;
        Viewport& top = scene.top();

        type_line(panel, u"polyline"_s);
        QCOMPARE(log_of(panel).last(), u"Point:"_s);
        scene.click(0, 0);
        // One point makes no line: Enter asks again and keeps it (#47).
        QCOMPARE(log_of(panel).last(), u"Next point; Esc to cancel:"_s);
        QTest::keyClick(&input_of(panel), Qt::Key_Return);
        QVERIFY(panel.waiting());
        QCOMPARE(log_of(panel).last(), u"The point has no default: type it, or Esc to cancel"_s);
        scene.click(10, 0);
        QCOMPARE(log_of(panel).last(), u"Next point; Enter to finish, Esc to cancel:"_s);
        QCOMPARE(top.overlay_lines(), 1U);
        scene.click(10, 10);
        QVERIFY(panel.withdraw_click());
        QCOMPARE(log_of(panel).last(), u"Next point; Enter to finish, Esc to cancel:"_s);
        QTest::keyClick(&input_of(panel), Qt::Key_Return);
        QVERIFY(!panel.waiting());
        QCOMPARE(top.overlay_lines(), 0U);
        QCOMPARE(log_of(panel).last(), u"Added a polyline of 2 points"_s);

        // One typed with the command waits for the next as well.
        type_line(panel, u"curve 0,0"_s);
        QCOMPARE(log_of(panel).last(), u"Next point; Esc to cancel:"_s);
        QVERIFY(panel.escape());

        // The second point of a line runs it; a double-click there undoes
        // the line, asks for the point again, and does not reach the
        // selection.
        const std::size_t before_line = scene.document.document().model().objects().size();
        type_line(panel, u"line 20,0"_s);
        QCOMPARE(log_of(panel).last(), u"To point:"_s);
        scene.click(5, 5);
        QVERIFY(!panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Added a line"_s);
        QVERIFY(panel.withdraw_click());
        QVERIFY(panel.waiting());
        QCOMPARE(log_of(panel).last(), u"To point:"_s);
        QCOMPARE(scene.document.document().model().objects().size(), before_line);
        scene.click(5, 5);
        QCOMPARE(log_of(panel).last(), u"Added a line"_s);
        QCOMPARE(scene.document.document().model().objects().size(), before_line + 1);
        // Once the document has changed since, the click is no longer the
        // last thing done: a late double-click undoes nothing.
        scene.document.undo();
        QVERIFY(!panel.withdraw_click());
        QCOMPARE(scene.document.document().model().objects().size(), before_line);
        QVERIFY(!panel.waiting());
    }

    // A click answers only a point that is a place: not a length, nor a
    // direction. A refused click gives nothing a double-click could take
    // back: the point an earlier click gave stays.
    void clicks_answer_only_places() {
        CubeToRound scene;
        QVERIFY(scene.open());
        CommandPanel& panel = *scene.panel;

        type_line(panel, u"circle"_s);
        scene.click(5, 5);
        QCOMPARE(log_of(panel).last(), u"Radius:"_s);
        scene.click(6, 6);
        QCOMPARE(log_of(panel).last(), u"Type the radius: a click gives only points"_s);
        QVERIFY(panel.withdraw_click());
        QCOMPARE(log_of(panel).last(), u"Type the radius: a click gives only points"_s);
        type_line(panel, u"2"_s);
        QVERIFY(!panel.waiting());
        QCOMPARE(log_of(panel).last(), u"Added a circle of radius 2 mm"_s);

        type_line(panel, u"cylinder"_s);
        scene.click(5, 5);
        QCOMPARE(log_of(panel).last(), u"Axis direction:"_s);
        scene.click(5, 5);
        QCOMPARE(log_of(panel).last(),
                 u"Type the axis direction: a click gives a place, not a direction"_s);
        QVERIFY(panel.waiting());
    }
};

}  // namespace

std::unique_ptr<QObject> make_command_panel_tests() { return std::make_unique<CommandPanelTest>(); }

}  // namespace lilivy::ui::test

#include "command_panel_test.moc"
