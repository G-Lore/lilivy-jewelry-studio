// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/selection.hpp"

#include <QColor>
#include <QImage>
#include <QLineEdit>
#include <QObject>
#include <QPoint>
#include <QSignalSpy>
#include <QString>
#include <QTest>

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using core::LayerTable;
using core::Millimetres;
using core::StandardView;
using geometry::Edit;
using geometry::ObjectId;
using namespace Qt::StringLiterals;

// Adds a box with one corner at the origin, on `layer`; returns its id.
ObjectId add_box(DocumentController& document, double x, double y, double z,
                 core::LayerId layer = LayerTable::kDefaultLayer) {
    auto edit = geometry::make_box(Millimetres{x}, Millimetres{y}, Millimetres{z})
                    .and_then([layer](const geometry::Shape& shape) {
                        return Edit::add_object("Box", layer, shape, Millimetres{0.1});
                    });
    if (!edit || !document.push(*std::move(edit))) {
        qFatal("Cannot add a box");
    }
    return document.document().model().objects().back().id;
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

std::vector<ObjectId> ids_of(const DocumentController& document) {
    const auto ids = document.selection().ids();
    return {ids.begin(), ids.end()};
}

// A main window, shown and active, with two boxes seen from the top: a
// small one, 10 mm high, standing in a corner of a wide flat one, 5 mm
// high. A click at (5, 5) meets the small one's top first; one at
// (20, 20) only the wide one.
struct TwoBoxes {
    DocumentController document;
    MainWindow window{document};
    ObjectId small{0};
    ObjectId wide{0};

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
        small = add_box(document, 10, 10, 10);
        wide = add_box(document, 30, 30, 5);
        return true;
    }

    [[nodiscard]] Viewport& top() const { return window.viewports().viewport(StandardView::Top); }

    // Takes the selection's gumball off the Top view until the selection
    // next changes: these tests are about picking, and a click on one of
    // its handles would be a drag (gumball_test.cpp). Where the handles lie
    // depends on the view's size in pixels, which the CI runner's screen
    // makes smaller.
    void hide_gumball() const { top().set_gumball(std::nullopt); }

    void click(float x, float y, Qt::KeyboardModifiers modifiers = Qt::NoModifier) const {
        Viewport& view = top();
        hide_gumball();
        QTest::mouseClick(&view, Qt::LeftButton, modifiers, pixel_of(view, x, y, 0.0F));
    }
};

class SelectionTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // A selection keeps ids in pick order, each once.
    void keeps_pick_order() {
        Selection selection;
        QVERIFY(selection.add(ObjectId{3}));
        QVERIFY(selection.add(ObjectId{1}));
        QVERIFY(!selection.add(ObjectId{3}));
        QVERIFY(selection.add(ObjectId{2}));
        QCOMPARE(std::vector<ObjectId>(selection.ids().begin(), selection.ids().end()),
                 (std::vector{ObjectId{3}, ObjectId{1}, ObjectId{2}}));
        QVERIFY(selection.remove(ObjectId{1}));
        QVERIFY(!selection.remove(ObjectId{1}));
        QVERIFY(!selection.contains(ObjectId{1}));
        QVERIFY(selection.retain([](ObjectId id) { return id != ObjectId{3}; }));
        QVERIFY(!selection.retain([](ObjectId) { return true; }));
        QCOMPARE(std::vector<ObjectId>(selection.ids().begin(), selection.ids().end()),
                 std::vector{ObjectId{2}});
        QVERIFY(selection.clear());
        QVERIFY(!selection.clear());
        QVERIFY(selection.empty());
    }

    void modifiers_choose_the_mode() {
        QCOMPARE(select_mode(Qt::NoModifier), SelectMode::Replace);
        QCOMPARE(select_mode(Qt::ShiftModifier), SelectMode::Add);
        QCOMPARE(select_mode(Qt::ControlModifier), SelectMode::Remove);
        QCOMPARE(select_mode(Qt::ControlModifier | Qt::ShiftModifier), SelectMode::Remove);
    }

    // A click on a box selects it, and the views highlight it; a click on
    // the other replaces it; Shift adds, Ctrl removes, a click on nothing
    // clears, and so does Esc.
    void clicks_select() {
        TwoBoxes scene;
        QVERIFY(scene.open());
        const QSignalSpy changed(&scene.document, &DocumentController::selection_changed);

        scene.click(5, 5);
        QCOMPARE(ids_of(scene.document), std::vector{scene.small});
        QVERIFY(scene.top().highlighted(scene.small));
        QVERIFY(scene.window.viewports().viewport(StandardView::Front).highlighted(scene.small));
        QCOMPARE(changed.count(), 1);
        scene.click(5, 5);
        QCOMPARE(changed.count(), 1);  // The same selection again: no signal.

        scene.click(20, 20);
        QCOMPARE(ids_of(scene.document), std::vector{scene.wide});
        QVERIFY(!scene.top().highlighted(scene.small));

        scene.click(5, 5, Qt::ShiftModifier);
        QCOMPARE(ids_of(scene.document), (std::vector{scene.wide, scene.small}));
        scene.click(-20, -20, Qt::ShiftModifier);  // Nothing there: no change.
        QCOMPARE(ids_of(scene.document), (std::vector{scene.wide, scene.small}));

        scene.click(20, 20, Qt::ControlModifier);
        QCOMPARE(ids_of(scene.document), std::vector{scene.small});

        scene.click(-20, -20);
        QVERIFY(scene.document.selection().empty());

        scene.click(5, 5);
        QTest::keyClick(&scene.top(), Qt::Key_Escape);
        QVERIFY(scene.document.selection().empty());
        QVERIFY(!scene.top().highlighted(scene.small));
    }

    // Near an edge, outside every face, a click picks the edge's object:
    // the wide box's right side, x = 30, seen from the top.
    void click_near_an_edge_picks_it() {
        TwoBoxes scene;
        QVERIFY(scene.open());
        Viewport& top = scene.top();
        const QPoint edge = pixel_of(top, 30, 15, 0);
        QTest::mouseClick(&top, Qt::LeftButton, Qt::NoModifier, edge + QPoint(3, 0));
        QCOMPARE(ids_of(scene.document), std::vector{scene.wide});
        scene.hide_gumball();
        QTest::mouseClick(&top, Qt::LeftButton, Qt::NoModifier, edge + QPoint(12, 0));
        QVERIFY(scene.document.selection().empty());
    }

    // An object on a locked layer cannot be picked, and one selected before
    // its layer was locked, or hidden, is let go.
    void locked_and_hidden_objects_are_not_selected() {
        TwoBoxes scene;
        QVERIFY(scene.open());
        scene.click(5, 5);
        QCOMPARE(ids_of(scene.document), std::vector{scene.small});

        QVERIFY(scene.document.push(Edit::set_layer_locked(LayerTable::kDefaultLayer, true)));
        QVERIFY(scene.document.selection().empty());
        QVERIFY(!scene.top().highlighted(scene.small));
        scene.click(5, 5);
        QVERIFY(scene.document.selection().empty());
        scene.document.select_all();
        QVERIFY(scene.document.selection().empty());

        QVERIFY(scene.document.push(Edit::set_layer_locked(LayerTable::kDefaultLayer, false)));
        scene.click(5, 5);
        QCOMPARE(ids_of(scene.document), std::vector{scene.small});
        QVERIFY(scene.document.push(Edit::set_layer_visible(LayerTable::kDefaultLayer, false)));
        QVERIFY(scene.document.selection().empty());
    }

    // A locked object is drawn, so it hides what is behind it: a click on
    // it picks nothing, not the object it hides.
    void locked_object_hides_what_is_behind_it() {
        DocumentController document;
        MainWindow window(document);
        window.resize(1000, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(document.push(
            Edit::add_layer("Reference", core::Rgb{.red = 9, .green = 9, .blue = 9})));
        const core::LayerId reference = document.document().layers().layers().back().id;
        add_box(document, 10, 10, 10, reference);  // Its top, z = 10, is nearest the eye.
        add_box(document, 30, 30, 5);
        QVERIFY(document.push(Edit::set_layer_locked(reference, true)));

        Viewport& top = window.viewports().viewport(StandardView::Top);
        QTest::mouseClick(&top, Qt::LeftButton, Qt::NoModifier, pixel_of(top, 5, 5, 0));
        QVERIFY(document.selection().empty());
    }

    // A double-click maximises a view, or restores the grid, and leaves the
    // selection as it was before its first click, on an object or not. Qt
    // sends a double-click as a click, then the double-click event, at the
    // same place; QtTest's mouseDClick sends only the second, so the click
    // is sent first here.
    void double_click_keeps_the_selection() {
        TwoBoxes scene;
        QVERIFY(scene.open());
        scene.click(5, 5);
        QCOMPARE(ids_of(scene.document), std::vector{scene.small});
        Viewport& top = scene.top();
        const auto double_click = [&top, &scene](float x, float y) {
            const QPoint at = pixel_of(top, x, y, 0);
            scene.hide_gumball();
            QTest::mouseClick(&top, Qt::LeftButton, Qt::NoModifier, at);
            scene.hide_gumball();
            QTest::mouseDClick(&top, Qt::LeftButton, Qt::NoModifier, at);
        };

        double_click(-20, -20);
        QCOMPARE(scene.window.viewports().maximised(), StandardView::Top);
        QCOMPARE(ids_of(scene.document), std::vector{scene.small});
        QVERIFY(top.highlighted(scene.small));

        double_click(20, 20);
        QCOMPARE(scene.window.viewports().maximised(), std::nullopt);
        QCOMPARE(ids_of(scene.document), std::vector{scene.small});

        // A double-click elsewhere than the last click takes nothing back.
        scene.click(20, 20);
        QCOMPARE(ids_of(scene.document), std::vector{scene.wide});
        scene.hide_gumball();
        QTest::mouseDClick(&top, Qt::LeftButton, Qt::NoModifier, pixel_of(top, -20, -20, 0));
        QCOMPARE(ids_of(scene.document), std::vector{scene.wide});
    }

    // Esc in the command line clears what is typed, and keeps the
    // selection the command is about to use; on an empty line it clears
    // the selection.
    void escape_in_the_command_line() {
        TwoBoxes scene;
        QVERIFY(scene.open());
        scene.click(5, 5);
        auto* input = scene.window.findChild<QLineEdit*>(u"command_input"_s);
        QVERIFY(input != nullptr);
        input->setFocus();
        QTest::keyClicks(input, u"del"_s);
        QTest::keyClick(input, Qt::Key_Escape);
        QVERIFY(input->text().isEmpty());
        QCOMPARE(ids_of(scene.document), std::vector{scene.small});
        QTest::keyClick(input, Qt::Key_Escape);
        QVERIFY(scene.document.selection().empty());
    }

    // Undoing the addition of a selected object takes it out of the
    // selection too, and says so.
    void selection_is_pruned_after_undo_of_an_add() {
        DocumentController document;
        const ObjectId box = add_box(document, 1, 1, 1);
        document.select(box, SelectMode::Replace);
        QCOMPARE(ids_of(document), std::vector{box});
        const QSignalSpy changed(&document, &DocumentController::selection_changed);
        document.undo();
        QVERIFY(document.selection().empty());
        QCOMPARE(changed.count(), 1);
        // A redo brings the object back, not its selection: it is not undoable.
        document.redo();
        QVERIFY(document.selection().empty());
    }

    // `delete` removes the selected objects in one step: Ctrl+Z brings both
    // back, where they were in the model.
    void delete_is_one_undo_step() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        const ObjectId first = add_box(document, 1, 1, 1);
        add_box(document, 2, 2, 2);
        const ObjectId third = add_box(document, 3, 3, 3);
        const auto order = [&document] {
            std::vector<ObjectId> ids;
            for (const geometry::Object& object : document.document().model().objects()) {
                ids.push_back(object.id);
            }
            return ids;
        };
        const std::vector<ObjectId> all = order();
        document.select(third, SelectMode::Add);
        document.select(first, SelectMode::Add);

        auto* input = window.findChild<QLineEdit*>(u"command_input"_s);
        QVERIFY(input != nullptr);
        input->setFocus();
        QTest::keyClicks(input, u"delete"_s);
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(document.document().model().objects().size(), 1U);
        QVERIFY(document.selection().empty());

        QTest::keyClick(input, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(order(), all);
        QTest::keyClick(input, Qt::Key_Z, Qt::ControlModifier);
        QCOMPARE(document.document().model().objects().size(), 2U);  // The third add, undone.
    }

    // Select all takes every selectable object, after those already
    // selected; select none empties the selection. Both are commands too.
    void select_all_and_none() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const ObjectId first = add_box(document, 1, 1, 1);
        const ObjectId second = add_box(document, 2, 2, 2);
        document.select(second, SelectMode::Replace);
        auto* input = panel.findChild<QLineEdit*>(u"command_input"_s);
        QVERIFY(input != nullptr);
        QTest::keyClicks(input, u"select all"_s);
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(ids_of(document), (std::vector{second, first}));
        QTest::keyClicks(input, u"select none"_s);
        QTest::keyClick(input, Qt::Key_Return);
        QVERIFY(document.selection().empty());
    }

    // Highlighting reads no geometry again, and changes what is drawn.
    void highlight_does_not_read_again() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& front = grid.viewport(StandardView::Front);
        DocumentController document;
        const ObjectId box = add_box(document, 1, 1, 1);
        const geometry::Object& object = document.document().model().objects().front();
        const std::array scene{SceneItem{.id = box,
                                         .revision = object.revision,
                                         .mesh = std::cref(object.mesh),
                                         .edges = std::cref(object.edges),
                                         .colour = QColor(Qt::blue)}};
        grid.set_scene(scene);
        grid.zoom_extents();
        const QImage plain = front.grabFramebuffer();
        const std::uint64_t reads = front.reads();

        const std::array ids{box};
        grid.set_highlighted(ids);
        QVERIFY(front.highlighted(box));
        const QImage highlighted = front.grabFramebuffer();
        QCOMPARE(front.reads(), reads);
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        const QPoint centre(plain.width() / 2, plain.height() / 2);
        QVERIFY(plain.pixelColor(centre) != highlighted.pixelColor(centre));
    }
};

}  // namespace

int run_selection_tests(int argc, char** argv) {
    SelectionTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "selection_test.moc"
