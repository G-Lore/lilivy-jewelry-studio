// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/geometry_jobs.hpp"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QLineEdit>
#include <QObject>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QWidget>

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <expected>
#include <latch>
#include <memory>
#include <numbers>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/native.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/file_path.hpp"
#include "lilivy/ui/main_window.hpp"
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

QString last_logged(const CommandPanel& panel) {
    const auto* log = panel.findChild<QPlainTextEdit*>(u"command_log"_s);
    if (log == nullptr) {
        qFatal("The command panel has no command_log");
    }
    return log->toPlainText().split(u'\n').last();
}

void type_line(const CommandPanel& panel, const QString& line) {
    QLineEdit& input = input_of(panel);
    QTest::keyClicks(&input, line);
    QTest::keyClick(&input, Qt::Key_Return);
}

constexpr core::Rgb kLandedColour{.red = 10, .green = 20, .blue = 30};

/// A job that holds no kernel data: it waits until `gate` opens or a stop
/// is asked for, then lands a layer named "Landed" on `document`, one undo
/// step; stopped, it lands nothing.
Job fake_job(std::latch& gate, DocumentController& document) {
    return [&gate, &document](std::span<const JobInput> /*inputs*/,
                              const geometry::Interrupt& interrupt)
               -> std::expected<Landing, geometry::GeometryError> {
        while (!gate.try_wait() && !interrupt.stopped()) {
            std::this_thread::yield();
        }
        if (interrupt.stopped()) {
            return std::unexpected(
                geometry::GeometryError{.kind = geometry::GeometryErrorKind::Cancelled,
                                        .message = core::Message::verbatim("stopped")});
        }
        return Landing{
            [&document] { document.push(geometry::Edit::add_layer("Landed", kLandedColour)); }};
    };
}

bool has_landed(const DocumentController& document) {
    return document.document().layers().id_of("Landed").has_value();
}

/// A main window, shown, with its command panel.
struct Shown {
    DocumentController document;
    MainWindow window{document};
    CommandPanel* panel = window.findChild<CommandPanel*>();

    Shown() {
        if (panel == nullptr) {
            qFatal("The main window has no command panel");
        }
        window.show();
        if (!QTest::qWaitForWindowExposed(&window)) {
            qFatal("The main window was never exposed");
        }
        // Active, so that Esc reaches the window's `escape` action.
        window.activateWindow();
        if (!QTest::qWaitForWindowActive(&window)) {
            qFatal("The main window never became active");
        }
    }

    [[nodiscard]] QAction& action(const QString& name) const {
        auto* found = window.findChild<QAction*>(name);
        if (found == nullptr) {
            qFatal("The main window has no action %s", qPrintable(name));
        }
        return *found;
    }
};

class GeometryJobsTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // While a job runs, the document is busy: a command that changes it is
    // refused at dispatch, Ctrl+Z is off and refused, a layer toggle is
    // refused by the controller, and New, Open and Import ask nothing; a
    // command that only
    // looks still runs. Esc cancels the job, which lands nothing. A job
    // released lands its edit, as one undo step.
    void a_job_makes_the_document_busy() {
        Shown shown;
        DocumentController& document = shown.document;
        type_line(*shown.panel, u"box 1 1 1"_s);
        QCOMPARE(document.document().model().objects().size(), 1U);
        const QSignalSpy busy(&document, &DocumentController::busy_changed);
        const QSignalSpy rejected(&document, &DocumentController::rejected);

        std::latch held{1};
        QVERIFY(document.jobs().start(u"Fake"_s, {}, fake_job(held, document)));
        QVERIFY(document.busy());
        QCOMPARE(busy.count(), 1);
        std::latch second{1};
        QVERIFY(!document.jobs().start(u"Second"_s, {}, fake_job(second, document)));

        type_line(*shown.panel, u"box 2 2 2"_s);
        QCOMPARE(last_logged(*shown.panel), u"Busy: Fake — Esc cancels"_s);
        // Refused before it asks for anything, not at its push.
        type_line(*shown.panel, u"box"_s);
        QCOMPARE(last_logged(*shown.panel), u"Busy: Fake — Esc cancels"_s);
        QVERIFY(!shown.panel->waiting());
        type_line(*shown.panel, u"undo"_s);
        QCOMPARE(last_logged(*shown.panel), u"Busy: Fake — Esc cancels"_s);
        QCOMPARE(document.document().model().objects().size(), 1U);
        type_line(*shown.panel, u"select all"_s);  // Changes nothing: runs.
        QCOMPARE(last_logged(*shown.panel), u"1 object selected"_s);

        QVERIFY(!shown.action(u"undo"_s).isEnabled());
        QVERIFY(!shown.action(u"cmd_undo"_s).isEnabled());  // Quick Commands' too.
        document.undo();
        QCOMPARE(document.document().model().objects().size(), 1U);
        QVERIFY(!document.push(
            geometry::Edit::set_layer_locked(core::LayerTable::kDefaultLayer, true)));
        QCOMPARE(rejected.last().at(0).toString(), u"Busy: Fake — Esc cancels"_s);
        QVERIFY(!document.document().layers().layer(core::LayerTable::kDefaultLayer)->get().locked);

        // New, Open and Import refuse before any dialog: the box made the
        // document unsaved, so New and Open would ask first, and Import
        // shows a file dialog.
        for (const QString& name : {u"new"_s, u"open"_s, u"import"_s}) {
            bool asked = false;
            QTimer::singleShot(0, &shown.window, [&asked] {
                if (QWidget* dialog = QApplication::activeModalWidget(); dialog != nullptr) {
                    asked = true;
                    dialog->close();
                }
            });
            shown.action(name).trigger();
            QCoreApplication::processEvents();
            QVERIFY2(!asked, qPrintable(name));
            QCOMPARE(document.document().model().objects().size(), 1U);
        }
        // Opened by any path, a file is refused, and the window keeps no
        // other design's name to save this one under.
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString elsewhere = directory.filePath(u"elsewhere.lilivy"_s);
        QVERIFY(geometry::save_document(to_path(elsewhere), geometry::Document{}).has_value());
        QVERIFY(!shown.window.open_from(elsewhere));
        QVERIFY(shown.window.file_path().isEmpty());
        QCOMPARE(document.document().model().objects().size(), 1U);

        // The menu's Select None only ever empties the selection.
        shown.action(u"select_none"_s).trigger();
        QVERIFY(document.selection().empty());
        QVERIFY(document.busy());
        QVERIFY(!shown.action(u"cmd_undo"_s).isEnabled());

        document.select_none();
        QTest::keyClick(&input_of(*shown.panel), Qt::Key_Escape);
        QVERIFY(wait_for_job(document));
        QCOMPARE(last_logged(*shown.panel), u"Cancelled"_s);
        QVERIFY(!has_landed(document));
        QCOMPARE(busy.count(), 2);
        QVERIFY(shown.action(u"undo"_s).isEnabled());

        std::latch released{1};
        QVERIFY(document.jobs().start(u"Fake"_s, {}, fake_job(released, document)));
        released.count_down();
        QVERIFY(wait_for_job(document));
        QVERIFY(has_landed(document));
        document.undo();  // The layer alone: one step.
        QVERIFY(!has_landed(document));
        QCOMPARE(document.document().model().objects().size(), 1U);
    }

    // A cancel asked for after the job has finished, before it landed,
    // still wins: the landing is dropped.
    void a_cancel_wins_over_a_job_not_landed() {
        DocumentController document;
        std::atomic<bool> finished{false};
        QVERIFY(document.jobs().start(
            u"Fake"_s, {},
            [&finished, &document](std::span<const JobInput> /*inputs*/,
                                   const geometry::Interrupt& /*interrupt*/)
                -> std::expected<Landing, geometry::GeometryError> {
                finished = true;
                return Landing{[&document] {
                    document.push(geometry::Edit::add_layer("Landed", kLandedColour));
                }};
            }));
        // The landing waits for this thread's event loop, which does not
        // run until the wait below.
        while (!finished) {
            std::this_thread::yield();
        }
        const QSignalSpy failed(&document.jobs(), &GeometryJobs::failed);
        document.jobs().cancel();
        QVERIFY(wait_for_job(document));
        QVERIFY(!has_landed(document));
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.last().at(0).toString(), u"Cancelled"_s);
    }

    // A landing that starts the next job leaves the document busy, and its
    // listeners last told it is.
    void a_landing_may_start_the_next_job() {
        std::latch never{1};
        DocumentController document;
        const QSignalSpy busy(&document, &DocumentController::busy_changed);
        QVERIFY(document.jobs().start(u"First"_s, {},
                                      [&document, &never](std::span<const JobInput> /*inputs*/,
                                                          const geometry::Interrupt& /*interrupt*/)
                                          -> std::expected<Landing, geometry::GeometryError> {
                                          return Landing{[&document, &never] {
                                              document.jobs().start(u"Second"_s, {},
                                                                    fake_job(never, document));
                                          }};
                                      }));
        QTRY_VERIFY_WITH_TIMEOUT(document.jobs().title() == u"Second"_s, 3'600'000);
        QVERIFY(document.busy());
        QCOMPARE(busy.last().at(0).toBool(), true);
        document.jobs().cancel();
        QVERIFY(wait_for_job(document));
        QCOMPARE(busy.last().at(0).toBool(), false);
    }

    // A difference of a box and two spheres runs on the worker and lands
    // what the same boolean makes on this thread, as one undo step.
    void difference_runs_on_the_worker() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const auto objects = [&document] { return document.document().model().objects(); };
        type_line(panel, u"box 10 10 10"_s);
        type_line(panel, u"sphere 0,0 4"_s);
        type_line(panel, u"sphere 10,10 4"_s);
        QCOMPARE(objects().size(), 3U);
        std::vector<geometry::Shape> shapes;
        for (const geometry::Object& object : objects()) {
            shapes.push_back(object.shape);
        }
        const auto expected =
            geometry::boolean_difference(shapes.front(), std::span{shapes}.subspan(1));
        QVERIFY(expected.has_value());

        document.select_all();
        type_line(panel, u"difference"_s);
        QCOMPARE(last_logged(panel), u"Difference… (Esc cancels)"_s);
        QVERIFY(document.busy());  // It lands from the event loop, not before.
        QVERIFY(wait_for_job(document));
        QCOMPARE(last_logged(panel), u"Took 2 tools from the target"_s);
        QCOMPARE(objects().size(), 1U);
        const double volume = geometry::volume(objects().front().shape).value_or(0.0);
        QVERIFY(std::abs(volume - geometry::volume(*expected).value_or(-1.0)) < 1e-6);
        QVERIFY(std::abs(volume - (1000.0 - (2.0 * 32.0 / 3.0 * std::numbers::pi))) < 1e-3);
        QVERIFY(!objects().front().mesh.triangles.empty());

        document.undo();
        QCOMPARE(objects().size(), 3U);
    }

    // Closing the window while a job runs cancels the job and closes once
    // it has ended, landing nothing; destroying the document's controller
    // mid-job stops the job and waits for it.
    void closing_mid_job_lands_nothing() {
        {
            std::latch never{1};
            Shown shown;
            QVERIFY(shown.document.jobs().start(u"Fake"_s, {}, fake_job(never, shown.document)));
            QVERIFY(!shown.window.close());
            QVERIFY(shown.window.isVisible());
            QVERIFY(wait_for_job(shown.document));
            QTRY_VERIFY_WITH_TIMEOUT(!shown.window.isVisible(), 3'600'000);
            QVERIFY(!has_landed(shown.document));
        }
        {
            std::latch never{1};  // First: it outlives the job's join.
            DocumentController document;
            QVERIFY(document.jobs().start(u"Fake"_s, {}, fake_job(never, document)));
            QVERIFY(document.busy());
        }  // Stopped and joined here, or this hangs.
    }

    // Esc, in order: cancels the command that waits; else the job that
    // runs; else it is Select None.
    void escape_takes_the_prompt_then_the_job_then_the_selection() {
        Shown shown;
        DocumentController& document = shown.document;
        type_line(*shown.panel, u"box 1 1 1"_s);
        document.select_all();

        type_line(*shown.panel, u"box"_s);
        QVERIFY(shown.panel->waiting());
        QTest::keyClick(&input_of(*shown.panel), Qt::Key_Escape);
        QVERIFY(!shown.panel->waiting());
        QCOMPARE(last_logged(*shown.panel), u"Cancelled"_s);
        QCOMPARE(document.selection().ids().size(), 1U);

        std::latch never{1};
        QVERIFY(document.jobs().start(u"Fake"_s, {}, fake_job(never, document)));
        QTest::keyClick(&input_of(*shown.panel), Qt::Key_Escape);
        QVERIFY(wait_for_job(document));
        QCOMPARE(last_logged(*shown.panel), u"Cancelled"_s);
        QCOMPARE(document.selection().ids().size(), 1U);

        QTest::keyClick(&input_of(*shown.panel), Qt::Key_Escape);
        QVERIFY(document.selection().empty());
    }
};

}  // namespace

std::unique_ptr<QObject> make_geometry_jobs_tests() { return std::make_unique<GeometryJobsTest>(); }

}  // namespace lilivy::ui::test

#include "geometry_jobs_test.moc"
