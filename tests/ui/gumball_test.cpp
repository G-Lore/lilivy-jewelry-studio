// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/gumball.hpp"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QDialog>
#include <QEvent>
#include <QMouseEvent>
#include <QObject>
#include <QPoint>
#include <QPointF>
#include <QSettings>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/gumball.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/transform.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using core::StandardView;
using geometry::ObjectId;
using namespace Qt::StringLiterals;

// Where `view` draws the world point `point`, in its pixels.
QPoint pixel_of(const Viewport& view, const core::Point3& point) {
    const float aspect = static_cast<float>(view.width()) / static_cast<float>(view.height());
    const core::Vec3 ndc =
        core::transform_point(view.camera().projection(aspect) * view.camera().view(),
                              {.x = static_cast<float>(point.x),
                               .y = static_cast<float>(point.y),
                               .z = static_cast<float>(point.z)});
    return {
        static_cast<int>(std::lround((ndc.x + 1.0F) / 2.0F * static_cast<float>(view.width()))),
        static_cast<int>(std::lround((1.0F - ndc.y) / 2.0F * static_cast<float>(view.height())))};
}

// Sends a move of the mouse to `view` with `buttons` held: QTest::mouseMove
// moves the real cursor, which on a scaled screen lands between pixels.
void move_to(Viewport& view, QPoint where, Qt::MouseButtons buttons) {
    QMouseEvent move(QEvent::MouseMove, QPointF(where), view.mapToGlobal(QPointF(where)),
                     Qt::NoButton, buttons, Qt::NoModifier);
    QCoreApplication::sendEvent(&view, &move);
}

// A main window with one 10 mm cube, a corner at the origin, selected.
struct Cube {
    DocumentController document;
    MainWindow window{document};
    ObjectId cube{0};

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
        auto edit =
            geometry::make_box(core::Millimetres{10.0}, core::Millimetres{10.0},
                               core::Millimetres{10.0})
                .and_then([](const geometry::Shape& shape) {
                    return geometry::Edit::add_object("Box", core::LayerTable::kDefaultLayer, shape,
                                                      core::Millimetres{0.1});
                });
        if (!edit || !document.push(*std::move(edit))) {
            return false;
        }
        cube = document.document().model().objects().front().id;
        document.set_selection(std::array{cube});
        return true;
    }

    [[nodiscard]] Viewport& top() const { return window.viewports().viewport(StandardView::Top); }

    [[nodiscard]] core::Aabb bounds() const {
        return core::bounds(document.document().model().objects().front().mesh)
            .value_or(core::Aabb{});
    }

    // Where the Top view draws the X arrow, `fraction` of the way to its tip.
    [[nodiscard]] QPoint on_x_arrow(double fraction) const {
        Viewport& view = top();
        const core::Point3 centre = view.gumball().value_or(core::Point3{});
        for (const core::GumballLine& line : view.gumball_lines()) {
            if (line.handle ==
                    core::Handle{.kind = core::HandleKind::Move, .axis = core::GumballAxis::X} &&
                line.line.points.size() == 2) {
                const core::Point3& tip = line.line.points.back();
                return pixel_of(view, {.x = centre.x + ((tip.x - centre.x) * fraction),
                                       .y = centre.y,
                                       .z = centre.z});
            }
        }
        return {};
    }

    // How many millimetres one pixel spans along X in the Top view.
    [[nodiscard]] double mm_per_pixel() const {
        // Unrounded: a whole pixel either way at 100 mm is 0.1 % off.
        const Viewport& view = top();
        const float aspect = static_cast<float>(view.width()) / static_cast<float>(view.height());
        const core::Mat4 to_clip = view.camera().projection(aspect) * view.camera().view();
        const core::Vec3 origin = core::transform_point(to_clip, {.x = 0.0F, .y = 0.0F, .z = 0.0F});
        const core::Vec3 hundred =
            core::transform_point(to_clip, {.x = 100.0F, .y = 0.0F, .z = 0.0F});
        const double pixels =
            static_cast<double>(hundred.x - origin.x) / 2.0 * static_cast<double>(view.width());
        return 100.0 / pixels;
    }

    // Every view's reads of the model so far.
    [[nodiscard]] std::uint64_t reads() const {
        std::uint64_t total = 0;
        for (const StandardView view : {StandardView::Top, StandardView::Front, StandardView::Right,
                                        StandardView::Perspective}) {
            total += window.viewports().viewport(view).reads();
        }
        return total;
    }
};

class GumballTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // Every test starts from the default settings (all ui tests share one
    // file): a test that fails before it restores a switch it turned off
    // must not take the tests after it down too.
    void init() { QSettings{}.clear(); }

    // The gumball sits at the selection's centre, and only while something
    // is selected.
    void sits_at_the_selection_centre() {
        Cube scene;
        QVERIFY(scene.open());
        const auto centre = scene.top().gumball();
        QVERIFY(centre.has_value());
        QCOMPARE(centre->x, 5.0);
        QCOMPARE(centre->y, 5.0);
        QCOMPARE(centre->z, 5.0);
        scene.document.select_none();
        QVERIFY(!scene.top().gumball().has_value());
    }

    // It is not over the views while a form is open, whatever is selected
    // meanwhile, and a drag going on as one opens moves nothing; it is back
    // once the form closes.
    void stands_aside_for_a_form() {
        Cube scene;
        QVERIFY(scene.open());
        auto* const button = scene.window.findChild<QAction*>(u"cmd_ring_shank"_s);
        QVERIFY(button != nullptr);
        Viewport& top = scene.top();
        const QPoint press = scene.on_x_arrow(0.85);
        QTest::mousePress(&top, Qt::LeftButton, Qt::NoModifier, press);
        move_to(top, press + QPoint(40, 0), Qt::LeftButton);
        QVERIFY(top.previewed(scene.cube));
        button->trigger();
        QVERIFY(!top.previewed(scene.cube));
        QVERIFY(!top.gumball().has_value());
        QTest::mouseRelease(&top, Qt::LeftButton, Qt::NoModifier, press + QPoint(40, 0));
        QVERIFY(std::abs(scene.bounds().min.x) < 1e-9);
        scene.document.select_none();
        scene.document.set_selection(std::array{scene.cube});
        QVERIFY(!top.gumball().has_value());
        QTest::keyClick(&scene.window, Qt::Key_Escape);
        QCOMPARE(scene.document.selection().ids().size(), 1U);
        QVERIFY(top.gumball().has_value());
    }

    // The handle under the cursor is the one highlighted.
    void hovering_highlights_a_handle() {
        Cube scene;
        QVERIFY(scene.open());
        move_to(scene.top(), scene.on_x_arrow(0.85), Qt::NoButton);
        const auto hovered = scene.top().hovered_handle();
        QVERIFY(hovered.has_value());
        QVERIFY(*hovered ==
                (core::Handle{.kind = core::HandleKind::Move, .axis = core::GumballAxis::X}));
        move_to(scene.top(), scene.on_x_arrow(3.0), Qt::NoButton);
        QVERIFY(!scene.top().hovered_handle().has_value());

        // Placed elsewhere, the gumball is no longer under the cursor.
        move_to(scene.top(), scene.on_x_arrow(0.85), Qt::NoButton);
        QVERIFY(scene.top().hovered_handle().has_value());
        scene.top().set_gumball(core::Point3{.x = 50.0, .y = 50.0, .z = 50.0});
        QVERIFY(!scene.top().hovered_handle().has_value());
    }

    // A drag that goes out and comes back to within a click's distance of
    // the press still places the cube where it ended.
    void a_drag_back_near_the_press_still_moves() {
        Cube scene;
        QVERIFY(scene.open());
        Viewport& top = scene.top();
        const QPoint press = scene.on_x_arrow(0.85);
        QTest::mousePress(&top, Qt::LeftButton, Qt::NoModifier, press);
        move_to(top, press + QPoint(40, 0), Qt::LeftButton);
        move_to(top, press + QPoint(2, 0), Qt::LeftButton);
        QTest::mouseRelease(&top, Qt::LeftButton, Qt::NoModifier, press + QPoint(2, 0));
        const double expected = 2.0 * scene.mm_per_pixel();
        QVERIFY2(std::abs(scene.bounds().min.x - expected) < 1e-3,
                 qPrintable(u"min x %1, expected %2"_s.arg(scene.bounds().min.x).arg(expected)));
    }

    // A drag shorter than Qt's own distance counts once it snaps to a point,
    // which can be that near; the shake of a click beside one does not (#52).
    void a_short_drag_onto_a_point_moves() {
        Cube scene;
        QVERIFY(scene.open());
        Viewport& top = scene.top();
        const QPoint press = scene.on_x_arrow(0.85);
        constexpr int kNear = 6;  // Pixels, under both distances.
        const double pressed_x =
            5.0 + (scene.mm_per_pixel() *
                   (press.x() - pixel_of(top, {.x = 5.0, .y = 5.0, .z = 5.0}).x()));
        const double corner_x = pressed_x + (kNear * scene.mm_per_pixel());
        auto other =
            geometry::make_box(core::Millimetres{10.0}, core::Millimetres{10.0},
                               core::Millimetres{10.0})
                .and_then([&](const geometry::Shape& shape) {
                    return geometry::transform(
                        shape,
                        core::Transform::translation({.x = corner_x, .y = 5.0, .z = 0.0}).value());
                })
                .and_then([](const geometry::Shape& shape) {
                    return geometry::Edit::add_object("Other", core::LayerTable::kDefaultLayer,
                                                      shape, core::Millimetres{0.1});
                });
        QVERIFY(other.has_value());
        QVERIFY(scene.document.push(*std::move(other)));
        scene.document.set_selection(std::array{scene.cube});

        QTest::mousePress(&top, Qt::LeftButton, Qt::NoModifier, press);
        move_to(top, press + QPoint(2, 0), Qt::LeftButton);
        QTest::mouseRelease(&top, Qt::LeftButton, Qt::NoModifier, press + QPoint(2, 0));
        QVERIFY2(std::abs(scene.bounds().min.x) < 1e-9, "a click moved the cube");

        QTest::mousePress(&top, Qt::LeftButton, Qt::NoModifier, press);
        move_to(top, press + QPoint(kNear, 0), Qt::LeftButton);
        QVERIFY(top.previewed(scene.cube));
        QTest::mouseRelease(&top, Qt::LeftButton, Qt::NoModifier, press + QPoint(kNear, 0));
        const double expected = corner_x - pressed_x;
        QVERIFY2(std::abs(scene.bounds().min.x - expected) < scene.mm_per_pixel(),
                 qPrintable(u"min x %1, expected %2"_s.arg(scene.bounds().min.x).arg(expected)));
    }

    // A quick second press on a handle, which Qt sends as a double-click,
    // drags the handle: it neither maximises the view nor takes back the
    // click before it.
    void a_double_click_on_a_handle_drags_it() {
        Cube scene;
        QVERIFY(scene.open());
        Viewport& top = scene.top();
        const QPoint at = scene.on_x_arrow(0.85);
        scene.document.select_none();
        QTest::mouseClick(&top, Qt::LeftButton, Qt::NoModifier, at);  // The first click.
        scene.document.set_selection(std::array{scene.cube});
        QVERIFY(top.gumball().has_value());

        const QSignalSpy pressed(&top, &Viewport::gumball_pressed);
        const QSignalSpy maximised(&top, &Viewport::double_clicked);
        const QSignalSpy withdrawn(&top, &Viewport::click_withdrawn);
        QTest::mouseDClick(&top, Qt::LeftButton, Qt::NoModifier, at);
        QCOMPARE(pressed.count(), 1);
        QCOMPARE(maximised.count(), 0);
        QCOMPARE(withdrawn.count(), 0);
        QCOMPARE(scene.document.selection().ids().size(), std::size_t{1});
    }

    // Dragging the X arrow 60 pixels right in Top previews the move without
    // reading the model again, and the release moves the cube by as much,
    // as one undo step.
    void dragging_the_x_arrow_moves_the_cube() {
        Cube scene;
        QVERIFY(scene.open());
        Viewport& top = scene.top();
        const QPoint press = scene.on_x_arrow(0.85);
        const QPoint release = press + QPoint(60, 0);
        const double expected = 60.0 * scene.mm_per_pixel();

        const std::uint64_t reads = scene.reads();
        QTest::mousePress(&top, Qt::LeftButton, Qt::NoModifier, press);
        for (int step = 1; step <= 6; ++step) {
            move_to(top, press + QPoint(10 * step, 0), Qt::LeftButton);
        }
        QVERIFY(top.previewed(scene.cube));
        QCOMPARE(scene.reads(), reads);                  // A preview, not a new scene.
        QVERIFY(std::abs(scene.bounds().min.x) < 1e-9);  // The document is as it was.
        const auto moved_centre = top.gumball();
        QVERIFY(moved_centre.has_value());
        QVERIFY2(
            std::abs(moved_centre->x - (5.0 + expected)) < 1e-3,
            qPrintable(u"gumball x %1, expected %2"_s.arg(moved_centre->x).arg(5.0 + expected)));

        QTest::mouseRelease(&top, Qt::LeftButton, Qt::NoModifier, release);
        QVERIFY(!top.previewed(scene.cube));
        QVERIFY2(std::abs(scene.bounds().min.x - expected) < 1e-3,
                 qPrintable(u"min x %1, expected %2"_s.arg(scene.bounds().min.x).arg(expected)));
        QVERIFY(std::abs(scene.bounds().min.y) < 1e-9);
        QCOMPARE(scene.document.document().model().objects().front().id, scene.cube);

        scene.document.undo();  // The drag, one step.
        QVERIFY(std::abs(scene.bounds().min.x) < 1e-9);
        scene.document.undo();  // The cube's addition.
        QVERIFY(scene.document.document().model().objects().empty());
    }

    // A press and release on a handle with no drag between moves nothing.
    void a_click_on_a_handle_moves_nothing() {
        Cube scene;
        QVERIFY(scene.open());
        Viewport& top = scene.top();
        const QPoint press = scene.on_x_arrow(0.85);
        QTest::mousePress(&top, Qt::LeftButton, Qt::NoModifier, press);
        QTest::mouseRelease(&top, Qt::LeftButton, Qt::NoModifier, press);
        scene.document.undo();  // Only the cube's addition is there to undo.
        QVERIFY(scene.document.document().model().objects().empty());
    }

    // Esc in the middle of a drag cancels it: nothing is pushed, the preview
    // ends, the release does nothing, and the selection stays.
    void escape_cancels_a_drag() {
        Cube scene;
        QVERIFY(scene.open());
        Viewport& top = scene.top();
        const QPoint press = scene.on_x_arrow(0.85);
        QTest::mousePress(&top, Qt::LeftButton, Qt::NoModifier, press);
        move_to(top, press + QPoint(40, 0), Qt::LeftButton);
        QVERIFY(top.previewed(scene.cube));

        QTest::keyClick(&scene.window, Qt::Key_Escape);
        QVERIFY(!top.previewed(scene.cube));
        move_to(top, press + QPoint(80, 0), Qt::LeftButton);
        QVERIFY(!top.previewed(scene.cube));
        QTest::mouseRelease(&top, Qt::LeftButton, Qt::NoModifier, press + QPoint(80, 0));

        QVERIFY(std::abs(scene.bounds().min.x) < 1e-9);
        QCOMPARE(scene.document.selection().ids().size(), std::size_t{1});
        scene.document.undo();
        QVERIFY(scene.document.document().model().objects().empty());
    }

    // File > New during a drag, with the cube not saved: the drag ends
    // before the question, which takes the mouse and so the release; so
    // does File > Open's dialog, with the cube saved. After a Cancel nothing
    // runs on unheld, nothing moved, and the view picks again at once: the
    // next click, on nothing, empties the selection.
    void a_dialog_during_a_drag_ends_it() {
        Cube scene;
        QVERIFY(scene.open());
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        Viewport& top = scene.top();
        const QPoint press = scene.on_x_arrow(0.85);
        const QPoint nothing(5, 5);  // A corner of the view, far from the cube.
        for (const QString& action_name : {u"new"_s, u"open"_s}) {
            if (action_name == u"open"_s) {
                QVERIFY(scene.window.save_to(directory.filePath(u"cube.lilivy"_s)));
                scene.document.set_selection(std::array{scene.cube});
            }
            auto* action = scene.window.findChild<QAction*>(action_name);
            QVERIFY(action != nullptr);
            QTest::mousePress(&top, Qt::LeftButton, Qt::NoModifier, press);
            move_to(top, press + QPoint(40, 0), Qt::LeftButton);
            QVERIFY(top.previewed(scene.cube));

            // Cancels the question, or the Open dialog, once it is up.
            bool asked = false;
            QTimer::singleShot(0, &scene.window, [&asked] {
                if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    asked = true;
                    dialog->reject();
                }
            });
            action->trigger();
            QVERIFY2(asked, qPrintable(action_name));
            QVERIFY2(!top.previewed(scene.cube), qPrintable(action_name));
            // The release went to the dialog: the view sees the button up.
            move_to(top, press + QPoint(80, 0), Qt::NoButton);
            QVERIFY2(!top.previewed(scene.cube), qPrintable(action_name));
            QTest::mouseClick(&top, Qt::LeftButton, Qt::NoModifier, nothing);
            QVERIFY2(scene.document.selection().ids().empty(), qPrintable(action_name));
            QVERIFY(std::abs(scene.bounds().min.x) < 1e-9);
            QCOMPARE(scene.document.document().model().objects().size(), std::size_t{1});
        }
    }

    // The status bar's Gumball chip off: no view draws it, with the cube
    // still selected, and a drag going on ends, moving nothing; on again,
    // it is back at the selection's centre.
    void gumball_off_draws_none_and_ends_a_drag() {
        Cube scene;
        QVERIFY(scene.open());
        Viewport& top = scene.top();
        auto* chip = scene.window.findChild<QToolButton*>(u"status_gumball"_s);
        QVERIFY(chip != nullptr);
        QVERIFY(chip->isChecked());
        const QPoint press = scene.on_x_arrow(0.85);
        QTest::mousePress(&top, Qt::LeftButton, Qt::NoModifier, press);
        move_to(top, press + QPoint(40, 0), Qt::LeftButton);
        QVERIFY(top.previewed(scene.cube));

        chip->click();
        for (const StandardView view : {StandardView::Top, StandardView::Front, StandardView::Right,
                                        StandardView::Perspective}) {
            QVERIFY(!scene.window.viewports().viewport(view).gumball().has_value());
        }
        QVERIFY(!top.previewed(scene.cube));
        QTest::mouseRelease(&top, Qt::LeftButton, Qt::NoModifier, press + QPoint(80, 0));
        QVERIFY(std::abs(scene.bounds().min.x) < 1e-9);
        QCOMPARE(scene.document.selection().ids().size(), std::size_t{1});
        QVERIFY(!top.gumball().has_value());

        chip->click();  // Back on, for the tests that follow.
        const auto centre = top.gumball();
        QVERIFY(centre.has_value());
        QCOMPARE(centre->x, 5.0);
    }
};

}  // namespace

std::unique_ptr<QObject> make_gumball_tests() { return std::make_unique<GumballTest>(); }

}  // namespace lilivy::ui::test

#include "gumball_test.moc"
