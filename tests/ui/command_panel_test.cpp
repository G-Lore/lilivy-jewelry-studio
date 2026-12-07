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

#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/layer_colours.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/viewport.hpp"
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
        QVERIFY2(log_of(panel).last().contains(u"do not overlap"_s),
                 qPrintable(log_of(panel).last()));
        QCOMPARE(objects().size(), 3U);
        QCOMPARE(document.selection().ids().size(), 2U);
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
};

}  // namespace

int run_command_panel_tests(int argc, char** argv) {
    CommandPanelTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "command_panel_test.moc"
