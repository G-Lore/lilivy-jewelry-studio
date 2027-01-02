// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/viewport.hpp"

#include <QAction>
#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QEvent>
#include <QImage>
#include <QLabel>
#include <QList>
#include <QMenu>
#include <QMouseEvent>
#include <QObject>
#include <QPaintEvent>
#include <QPoint>
#include <QPointF>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QString>
#include <QSurfaceFormat>
#include <QTest>
#include <QToolButton>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <tuple>
#include <utility>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/theme.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using core::StandardView;
using namespace Qt::StringLiterals;

// A unit cube's six faces, each with positions of its own and wound
// outward, as tessellation gives them: built here so that the test needs
// no kernel.
core::Mesh cube() {
    core::Mesh mesh;
    // Each face: an origin corner and two edges, the second turning
    // counter-clockwise from the first seen from outside.
    struct Face {
        core::Point3 origin;
        core::Point3 u;
        core::Point3 v;
    };
    const std::array faces{
        Face{{0, 0, 0}, {0, 1, 0}, {1, 0, 0}},  // z = 0, facing −Z
        Face{{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  // z = 1, facing +Z
        Face{{0, 0, 0}, {1, 0, 0}, {0, 0, 1}},  // y = 0, facing −Y
        Face{{0, 1, 0}, {0, 0, 1}, {1, 0, 0}},  // y = 1, facing +Y
        Face{{0, 0, 0}, {0, 0, 1}, {0, 1, 0}},  // x = 0, facing −X
        Face{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},  // x = 1, facing +X
    };
    for (const Face& face : faces) {
        const auto first = static_cast<std::uint32_t>(mesh.positions.size());
        const auto corner = [&](double a, double b) {
            return core::Point3{.x = face.origin.x + (a * face.u.x) + (b * face.v.x),
                                .y = face.origin.y + (a * face.u.y) + (b * face.v.y),
                                .z = face.origin.z + (a * face.u.z) + (b * face.v.z)};
        };
        mesh.positions.push_back(corner(0, 0));
        mesh.positions.push_back(corner(1, 0));
        mesh.positions.push_back(corner(1, 1));
        mesh.positions.push_back(corner(0, 1));
        mesh.triangles.push_back({first, first + 1, first + 2});
        mesh.triangles.push_back({first, first + 2, first + 3});
    }
    return mesh;
}

// The unit cube's twelve edges: every pair of corners one unit apart.
core::Wireframe cube_edges() {
    core::Wireframe wireframe;
    for (int from = 0; from < 8; ++from) {
        for (const int axis : {1, 2, 4}) {
            if ((from & axis) == 0) {
                const int to = from | axis;
                const auto corner = [](int bits) {
                    return core::Point3{.x = static_cast<double>(bits & 1),
                                        .y = static_cast<double>((bits >> 1) & 1),
                                        .z = static_cast<double>((bits >> 2) & 1)};
                };
                wireframe.edges.push_back(core::Polyline{.points = {corner(from), corner(to)}});
            }
        }
    }
    return wireframe;
}

// A cube's mesh and edges, held for the scene items that refer to them.
struct Cube {
    core::Mesh mesh = cube();
    core::Wireframe edges = cube_edges();

    [[nodiscard]] SceneItem item(std::uint32_t id, std::uint32_t revision,
                                 const QColor& colour) const {
        return SceneItem{.id = geometry::ObjectId{id},
                         .revision = revision,
                         .mesh = std::cref(mesh),
                         .edges = std::cref(edges),
                         .colour = colour};
    }
};

// The pixel at the centre of what `view` draws, and one in its corner,
// where nothing of a fitted scene reaches: the clear colour.
struct Samples {
    QColor centre;
    QColor corner;
};

Samples sample(Viewport& view) {
    const QImage image = view.grabFramebuffer();
    return {.centre = image.pixelColor(image.width() / 2, image.height() / 2),
            .corner = image.pixelColor(1, 1)};
}

// Turns the wheel over the middle of `view` five steps away from the scene:
// 1.2⁵ ≈ 2.5 times as far.
void zoom_out(Viewport& view) {
    const QPointF centre(view.width() / 2.0, view.height() / 2.0);
    QWheelEvent away(centre, view.mapToGlobal(centre), QPoint(), QPoint(0, -5 * 120), Qt::NoButton,
                     Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&view, &away);
}

// Counts the times a widget is painted whole, from its making on.
class WholePaints final : public QObject {
public:
    explicit WholePaints(QWidget& widget) { widget.installEventFilter(this); }

    [[nodiscard]] int count() const noexcept { return count_; }

    bool eventFilter(QObject* watched, QEvent* event) override {
        const auto* const widget = qobject_cast<QWidget*>(watched);
        if (event->type() == QEvent::Paint && widget != nullptr) {
            const auto* const paint = dynamic_cast<QPaintEvent*>(event);
            if (paint != nullptr && paint->rect().contains(widget->rect())) {
                ++count_;
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    int count_ = 0;
};

class ViewportTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // The front view of a fitted cube has the cube in its centre; once the
    // scene is empty, the centre is the clear colour again. The clear colour
    // is the theme's view background.
    void box_is_drawn() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));

        Viewport& front = grid.viewport(StandardView::Front);
        const Samples empty = sample(front);
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        QCOMPARE(empty.centre, empty.corner);
        QCOMPARE(empty.corner, qcolour(Token::ViewBackground));

        const Cube cube;
        const std::array scene{cube.item(0, 0, QColor(Qt::yellow))};
        grid.set_scene(scene);
        grid.zoom_extents();
        const Samples drawn = sample(front);
        QCOMPARE(drawn.corner, empty.corner);
        QVERIFY(drawn.centre != drawn.corner);

        grid.set_scene({});
        const Samples cleared = sample(front);
        QCOMPARE(cleared.centre, cleared.corner);
    }

    // A change of theme alone repaints the whole of a view already shown, and
    // its empty corner is then the new theme's view background.
    void theme_change_repaints_a_view() {
        auto* const app = qobject_cast<QApplication*>(QCoreApplication::instance());
        QVERIFY(app != nullptr);
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& front = grid.viewport(StandardView::Front);
        static_cast<void>(sample(front));
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        const auto back_to_green = qScopeGuard([app] { set_theme(*app, Theme::Green); });
        for (const Theme theme : {Theme::Light, Theme::Gray, Theme::Blue, Theme::Dark}) {
            QCoreApplication::processEvents();  // What was still to be painted.
            WholePaints paints(front);
            set_theme(*app, theme);
            QTRY_VERIFY2(paints.count() > 0, qPrintable(theme_key(theme)));
            QCOMPARE(sample(front).corner, qcolour(Token::ViewBackground));
        }
    }

    // The gumball's handles are drawn in the theme's colour for each axis, by
    // a view that was there before the theme changed.
    void gumball_is_drawn_in_the_theme() {
        auto* const app = qobject_cast<QApplication*>(QCoreApplication::instance());
        QVERIFY(app != nullptr);
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& front = grid.viewport(StandardView::Front);
        static_cast<void>(sample(front));
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        front.set_gumball(core::Point3{});
        const auto back_to_green = qScopeGuard([app] { set_theme(*app, Theme::Green); });
        for (const Theme theme : kThemes) {
            set_theme(*app, theme);
            const QImage drawn = front.grabFramebuffer();
            for (const Token handle :
                 {Token::ViewHandleX, Token::ViewHandleY, Token::ViewHandleZ}) {
                int pixels = 0;
                for (int y = 0; y < drawn.height(); ++y) {
                    for (int x = 0; x < drawn.width(); ++x) {
                        pixels += drawn.pixelColor(x, y) == qcolour(handle) ? 1 : 0;
                    }
                }
                QVERIFY2(
                    pixels > 0,
                    qPrintable(
                        u"%1: token %2"_s.arg(theme_key(theme)).arg(std::to_underlying(handle))));
            }
        }
    }

    // The camera a hidden view would be seen through has the fit it has yet
    // to make, and asking for it makes none: the view's own stays as it was
    // until it is painted, and then is that one.
    void camera_shown_has_the_fit_still_to_make() {
        ViewportGrid grid;
        grid.resize(800, 600);
        const Cube cube;
        const std::array scene{cube.item(0, 0, QColor(Qt::yellow))};
        grid.set_scene(scene);
        const Viewport& front = grid.viewport(StandardView::Front);
        const auto seen = [](const core::Camera& camera) {
            return (camera.projection(1.0F) * camera.view()).elements();
        };
        const auto before = seen(front.camera());
        QVERIFY(seen(front.camera_shown()) == before);
        grid.zoom_extents();
        QVERIFY(seen(front.camera_shown()) != before);
        QVERIFY(seen(front.camera()) == before);

        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        static_cast<void>(sample(grid.viewport(StandardView::Front)));
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        QVERIFY(seen(front.camera()) != before);
        QVERIFY(seen(front.camera_shown()) == seen(front.camera()));
    }

    // A view reads an item's geometry only when its id is new to it or its
    // revision changed; a new colour alone is no new geometry, and an id
    // left out is let go, so that bringing it back reads it again. None of
    // this needs a context: the reading is set_scene's.
    void scene_reads_only_new_or_changed_items() {
        Viewport view(StandardView::Front);
        const Cube cube;
        const auto set = [&view](std::initializer_list<SceneItem> items) {
            view.set_scene(std::span<const SceneItem>(items.begin(), items.size()));
        };

        set({cube.item(0, 0, QColor(Qt::yellow))});
        QCOMPARE(view.reads(), 1U);
        QCOMPARE(view.item_count(), 1U);

        set({cube.item(0, 0, QColor(Qt::yellow))});
        QCOMPARE(view.reads(), 1U);
        set({cube.item(0, 0, QColor(Qt::blue))});
        QCOMPARE(view.reads(), 1U);

        set({cube.item(0, 0, QColor(Qt::blue)), cube.item(1, 0, QColor(Qt::red))});
        QCOMPARE(view.reads(), 2U);
        QCOMPARE(view.item_count(), 2U);

        set({cube.item(0, 1, QColor(Qt::blue)), cube.item(1, 0, QColor(Qt::red))});
        QCOMPARE(view.reads(), 3U);

        set({cube.item(1, 0, QColor(Qt::red))});
        QCOMPARE(view.reads(), 3U);
        QCOMPARE(view.item_count(), 1U);
        set({cube.item(0, 1, QColor(Qt::blue)), cube.item(1, 0, QColor(Qt::red))});
        QCOMPARE(view.reads(), 4U);

        set({});
        QCOMPARE(view.item_count(), 0U);
    }

    // A new colour for an item the view holds changes what it draws, though
    // the geometry is not read again.
    void recolour_redraws_without_reading_geometry() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& front = grid.viewport(StandardView::Front);
        static_cast<void>(front.grabFramebuffer());
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }

        const Cube cube;
        const std::array yellow{cube.item(0, 0, QColor(Qt::yellow))};
        grid.set_scene(yellow);
        grid.zoom_extents();
        const Samples before = sample(front);
        QVERIFY(before.centre != before.corner);
        const std::uint64_t reads = front.reads();

        const std::array blue{cube.item(0, 0, QColor(Qt::blue))};
        grid.set_scene(blue);
        const Samples after = sample(front);
        QCOMPARE(front.reads(), reads);
        QVERIFY(after.centre != after.corner);
        QVERIFY(after.centre != before.centre);
    }

    // Each edge is a line strip of its own: two strips, one down the left
    // side and one down the right, draw nothing between them. Drawn as one
    // strip, the end of the first would join the start of the second
    // through the centre. A strip through the centre is drawn there.
    void edges_are_separate_strips() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& front = grid.viewport(StandardView::Front);
        static_cast<void>(front.grabFramebuffer());
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }

        // Seen from the front, x runs right and z up; y is depth.
        const core::Mesh no_faces;
        const core::Wireframe sides{.edges = {
                                        core::Polyline{.points = {{0, 0, 1}, {0, 0, 0}}},
                                        core::Polyline{},  // A seam: kept, not drawn.
                                        core::Polyline{.points = {{1, 0, 1}, {1, 0, 0}}},
                                    }};
        const core::Wireframe diagonal{.edges = {core::Polyline{.points = {{0, 0, 0}, {1, 0, 1}}}}};
        const auto item = [&no_faces](std::uint32_t id, const core::Wireframe& edges) {
            return SceneItem{.id = geometry::ObjectId{id},
                             .revision = 0,
                             .mesh = std::cref(no_faces),
                             .edges = std::cref(edges),
                             .colour = QColor(Qt::yellow)};
        };
        // Whether any pixel within one of the centre is not the background.
        const auto centre_drawn = [&front] {
            const QImage image = front.grabFramebuffer();
            const QColor background = image.pixelColor(1, 1);
            const int x = image.width() / 2;
            const int y = image.height() / 2;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (image.pixelColor(x + dx, y + dy) != background) {
                        return true;
                    }
                }
            }
            return false;
        };

        const std::array apart{item(0, sides)};
        grid.set_scene(apart);
        grid.zoom_extents();
        QVERIFY(!centre_drawn());

        const std::array crossed{item(0, sides), item(1, diagonal)};
        grid.set_scene(crossed);
        QVERIFY(centre_drawn());
    }

    // An object with no faces, a curve, is drawn in its own colour: drawn
    // in the face borders' near-black, it would barely show on the
    // background. A selected curve takes the highlight colour.
    void curve_is_drawn_in_its_colour() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& front = grid.viewport(StandardView::Front);
        static_cast<void>(front.grabFramebuffer());
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }

        // Seen from the front, x runs right and z up: a diagonal through
        // the centre of the fitted view.
        const core::Mesh no_faces;
        const core::Wireframe diagonal{.edges = {core::Polyline{.points = {{0, 0, 0}, {1, 0, 1}}}}};
        const QColor gold(0xD4, 0xAF, 0x37);
        const std::array scene{SceneItem{.id = geometry::ObjectId{0},
                                         .revision = 0,
                                         .mesh = std::cref(no_faces),
                                         .edges = std::cref(diagonal),
                                         .colour = gold}};
        grid.set_scene(scene);
        grid.zoom_extents();
        // Whether any pixel within one of the centre is `wanted`.
        const auto centre_has = [&front](const QColor& wanted) {
            const QImage image = front.grabFramebuffer();
            const int x = image.width() / 2;
            const int y = image.height() / 2;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (image.pixelColor(x + dx, y + dy) == wanted) {
                        return true;
                    }
                }
            }
            return false;
        };
        QVERIFY(centre_has(gold));

        const std::array selected{geometry::ObjectId{0}};
        grid.set_highlighted(selected);
        QVERIFY(centre_has(qcolour(Token::ViewHighlight)));
        QVERIFY(!centre_has(gold));
    }

    // A curve whose layer's colour is lost on the theme's background has an
    // outline that is not (#200), on both sides of it and not over it, though
    // the curve goes away from the eye; one that reads has none. Selected, it
    // is in the highlight's colour alone.
    void a_faint_curve_is_outlined() {
        auto* const app = qobject_cast<QApplication*>(QCoreApplication::instance());
        QVERIFY(app != nullptr);
        const auto back_to_green = qScopeGuard([app] { set_theme(*app, Theme::Green); });
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& front = grid.viewport(StandardView::Front);
        static_cast<void>(front.grabFramebuffer());
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        const core::Mesh no_faces;
        const core::Wireframe level{.edges = {core::Polyline{.points = {{0, 0, 0}, {1, 1, 0}}}}};
        const QColor gold(0xD4, 0xAF, 0x37);
        const QColor ruby(200, 40, 60);
        // The colours met going down the middle of the view, each once in a run.
        const auto colours_down = [&front] {
            const QImage image = front.grabFramebuffer();
            QList<QColor> met;
            for (int y = (image.height() / 2) - 10; y < (image.height() / 2) + 10; ++y) {
                const QColor pixel = image.pixelColor(image.width() / 2, y);
                if (met.isEmpty() || met.back() != pixel) {
                    met.append(pixel);
                }
            }
            return met;
        };
        for (const auto& [theme, curve, outlined] :
             {std::tuple{Theme::Green, gold, false}, std::tuple{Theme::Green, ruby, false},
              std::tuple{Theme::Light, gold, true}, std::tuple{Theme::Light, ruby, false},
              std::tuple{Theme::Gray, ruby, true}, std::tuple{Theme::Gray, gold, false}}) {
            set_theme(*app, theme);
            const std::array scene{SceneItem{.id = geometry::ObjectId{0},
                                             .revision = 0,
                                             .mesh = std::cref(no_faces),
                                             .edges = std::cref(level),
                                             .colour = curve}};
            grid.set_scene(scene);
            grid.zoom_extents();
            const QColor view = qcolour(Token::ViewBackground);
            const QColor outline = qcolour(Token::ViewOutline);
            const QList<QColor> expected =
                outlined ? QList{view, outline, curve, outline, view} : QList{view, curve, view};
            QCOMPARE(colours_down(), expected);
            const std::array selected{geometry::ObjectId{0}};
            grid.set_highlighted(selected);
            QCOMPARE(colours_down(), (QList{view, qcolour(Token::ViewHighlight), view}));
            grid.set_highlighted({});
        }
    }

    // The overlay's lines are drawn over the scene in the pick colour, on top
    // of the face they lie on, and go when the overlay is emptied. A line of
    // one point draws nothing, and is not counted.
    void overlay_is_drawn_over_the_scene() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& front = grid.viewport(StandardView::Front);

        // Seen from the front, x runs right and z up: a line across the
        // middle of the cube, on its front face and on its back one.
        const std::array lines{core::Polyline{.points = {{0, 0, 0.5}, {1, 0, 0.5}}},
                               core::Polyline{.points = {{0, 1, 0.5}, {1, 1, 0.5}}},
                               core::Polyline{.points = {{0.5, 0, 0.5}}}};
        grid.set_overlay(lines);
        QCOMPARE(front.overlay_lines(), 2U);

        static_cast<void>(front.grabFramebuffer());
        if (!front.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        const Cube cube;
        const std::array scene{cube.item(0, 0, QColor(Qt::yellow))};
        grid.set_scene(scene);
        grid.zoom_extents();
        // Whether any pixel within one of the centre is the pick colour's
        // orange, which neither the yellow faces nor the dark edges are.
        const auto centre_picked = [&front] {
            const QImage image = front.grabFramebuffer();
            const int x = image.width() / 2;
            const int y = image.height() / 2;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const QColor pixel = image.pixelColor(x + dx, y + dy);
                    if (pixel.red() > 200 && pixel.green() < 120 && pixel.blue() < 40) {
                        return true;
                    }
                }
            }
            return false;
        };
        QVERIFY(centre_picked());

        grid.set_overlay({});
        QCOMPARE(front.overlay_lines(), 0U);
        QVERIFY(!centre_picked());
    }

    // The construction grid is drawn when shown: the Top view, looking at
    // the origin, has its axes crossing at its centre, which is the clear
    // colour without the grid. It is no part of the scene: a fit to a unit
    // cube is the same fit with the grid as without, close to the cube,
    // though the grid is 200 mm across.
    void construction_grid_is_drawn_and_left_out_of_a_fit() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& top = grid.viewport(StandardView::Top);
        static_cast<void>(top.grabFramebuffer());
        if (!top.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        QVERIFY(!top.construction_grid());
        QCOMPARE(sample(top).centre, qcolour(Token::ViewBackground));
        grid.set_construction_grid(true);
        QVERIFY(top.construction_grid());
        QVERIFY(sample(top).centre != qcolour(Token::ViewBackground));

        const Cube cube;
        const std::array scene{cube.item(0, 0, QColor(Qt::yellow))};
        grid.set_scene(scene);
        grid.zoom_extents();
        static_cast<void>(top.grabFramebuffer());
        const float with_grid = top.camera().distance();
        grid.set_construction_grid(false);
        top.reset_camera();
        top.zoom_extents();
        static_cast<void>(top.grabFramebuffer());
        QCOMPARE(top.camera().distance(), with_grid);
        QVERIFY2(with_grid < 10.0F, qPrintable(QString::number(static_cast<double>(with_grid))));
    }

    // The grid is drawn however far its plane is from the scene: a unit cube
    // 50 mm above the Top view's plane, fitted, has the clip planes a few
    // millimetres around it, and the grid still shows around the cube.
    void construction_grid_is_drawn_far_from_the_scene() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& top = grid.viewport(StandardView::Top);
        static_cast<void>(top.grabFramebuffer());
        if (!top.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        Cube raised;
        for (core::Point3& point : raised.mesh.positions) {
            point.z += 50.0;
        }
        for (core::Polyline& edge : raised.edges.edges) {
            for (core::Point3& point : edge.points) {
                point.z += 50.0;
            }
        }
        const std::array scene{raised.item(0, 0, QColor(Qt::yellow))};
        grid.set_scene(scene);
        grid.set_construction_grid(true);
        grid.zoom_extents();
        // Whether any pixel is one of the grid's colours, which neither the
        // yellow faces, the dark edges nor the background is.
        const QImage image = top.grabFramebuffer();
        const std::array grid_colours{qcolour(Token::ViewGridMinor), qcolour(Token::ViewGridMajor),
                                      qcolour(Token::ViewAxisX), qcolour(Token::ViewAxisY)};
        bool found = false;
        for (int y = 0; y < image.height() && !found; ++y) {
            for (int x = 0; x < image.width() && !found; ++x) {
                found = std::ranges::contains(grid_colours, image.pixelColor(x, y));
            }
        }
        QVERIFY2(found, qPrintable(QString::number(static_cast<double>(top.camera().distance()))));
    }

    // The grid's minor lines are drawn while a millimetre is at least four
    // pixels, and left out once the camera zooms out past that.
    void minor_grid_lines_go_when_zoomed_out() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& top = grid.viewport(StandardView::Top);
        // From 100 mm, the view's height shows about 54 mm: over four
        // pixels to a millimetre in a view this size.
        QVERIFY2(top.minor_grid_shown(), qPrintable(QString::number(top.height())));
        zoom_out(top);
        QVERIFY2(!top.minor_grid_shown(),
                 qPrintable(QString::number(static_cast<double>(top.camera().distance()))));
    }

    // What is drawn follows `minor_grid_shown`: a 1 mm line is there from
    // the first camera, and gone zoomed out, while a 10 mm line stays.
    void minor_grid_lines_are_drawn_only_while_shown() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        grid.set_construction_grid(true);
        Viewport& top = grid.viewport(StandardView::Top);
        static_cast<void>(top.grabFramebuffer());
        if (!top.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        // Whether a line is drawn at (`x`, `y`) on the Top view's plane:
        // any pixel within one of where it falls is not the background.
        const auto line_at = [&top](float x, float y) {
            const QImage image = top.grabFramebuffer();
            const auto width = static_cast<float>(image.width());
            const auto height = static_cast<float>(image.height());
            const core::Vec3 ndc =
                core::transform_point(top.camera().projection(width / height) * top.camera().view(),
                                      {.x = x, .y = y, .z = 0.0F});
            const auto column = static_cast<int>((ndc.x + 1.0F) / 2.0F * width);
            const auto row = static_cast<int>((1.0F - ndc.y) / 2.0F * height);
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (image.pixelColor(column + dx, row + dy) != qcolour(Token::ViewBackground)) {
                        return true;
                    }
                }
            }
            return false;
        };
        // Halfway between the 1 mm lines across it, (5, 4.5) is on one
        // 1 mm line and over 4 mm from the nearest 10 mm line or axis:
        // about ten pixels, zoomed out.
        QVERIFY(top.minor_grid_shown());
        QVERIFY(line_at(5.0F, 4.5F));
        QVERIFY(line_at(10.0F, 4.5F));

        zoom_out(top);
        QVERIFY(!top.minor_grid_shown());
        QVERIFY(!line_at(5.0F, 4.5F));
        QVERIFY(line_at(10.0F, 4.5F));
    }

    // Double-clicking a view hides the other three; double-clicking it again
    // shows them all.
    void double_click_maximises_and_restores() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        constexpr std::array kViews{StandardView::Top, StandardView::Front, StandardView::Right,
                                    StandardView::Perspective};

        Viewport& front = grid.viewport(StandardView::Front);
        QTest::mouseDClick(&front, Qt::LeftButton, Qt::NoModifier, front.rect().center());
        QCOMPARE(grid.maximised(), StandardView::Front);
        for (const StandardView view : kViews) {
            QCOMPARE(grid.viewport(view).isVisible(), view == StandardView::Front);
        }
        QTRY_COMPARE(front.size(), grid.size());

        QTest::mouseDClick(&front, Qt::LeftButton, Qt::NoModifier, front.rect().center());
        QCOMPARE(grid.maximised(), std::nullopt);
        for (const StandardView view : kViews) {
            QVERIFY(grid.viewport(view).isVisible());
        }
        QTRY_VERIFY(front.width() < grid.width());
        QTRY_VERIFY(front.height() < grid.height());
    }

    // set_maximised shows the one view, or all four, and says so once per
    // change; asking for the state the grid is in says nothing.
    void set_maximised_signals_each_change() {
        ViewportGrid grid;
        const QSignalSpy changed(&grid, &ViewportGrid::maximised_changed);
        grid.set_maximised(StandardView::Right);
        QCOMPARE(grid.maximised(), StandardView::Right);
        QVERIFY(grid.viewport(StandardView::Top).isHidden());
        QVERIFY(!grid.viewport(StandardView::Right).isHidden());
        QCOMPARE(changed.count(), 1);
        grid.set_maximised(StandardView::Right);
        QCOMPARE(changed.count(), 1);
        grid.toggle_maximised(StandardView::Right);
        QCOMPARE(grid.maximised(), std::nullopt);
        QVERIFY(!grid.viewport(StandardView::Top).isHidden());
        QCOMPARE(changed.count(), 2);
        grid.set_maximised(std::nullopt);
        QCOMPARE(changed.count(), 2);
    }

    // Each view's title menu: Maximise is checked in the view that fills
    // the grid, whoever maximised it, and choosing it maximises its view or
    // restores the grid. An action added to the grid is in every menu.
    void title_menu_tracks_maximise() {
        ViewportGrid grid;
        const auto maximise = [&grid](StandardView view) {
            auto* action =
                grid.viewport(view).title_button().findChild<QAction*>(u"view_maximise"_s);
            if (action == nullptr) {
                qFatal("No Maximise in a title menu");
                std::unreachable();  // qFatal does not return, which MSVC cannot see.
            }
            return action;
        };
        QCOMPARE(grid.viewport(StandardView::Top).title_button().objectName(), u"view_title"_s);
        QCOMPARE(grid.viewport(StandardView::Top).title_button().text(), u"Top"_s);

        grid.set_maximised(StandardView::Top);
        QVERIFY(maximise(StandardView::Top)->isChecked());
        QVERIFY(!maximise(StandardView::Front)->isChecked());

        maximise(StandardView::Front)->trigger();
        QCOMPARE(grid.maximised(), StandardView::Front);
        QVERIFY(!maximise(StandardView::Top)->isChecked());
        QVERIFY(maximise(StandardView::Front)->isChecked());

        maximise(StandardView::Front)->trigger();
        QCOMPARE(grid.maximised(), std::nullopt);
        QVERIFY(!maximise(StandardView::Front)->isChecked());

        QAction shared(u"Shared"_s);
        grid.add_title_action(shared);
        for (const StandardView view : {StandardView::Top, StandardView::Front, StandardView::Right,
                                        StandardView::Perspective}) {
            QVERIFY(grid.viewport(view).title_button().menu()->actions().contains(&shared));
        }
    }

    // The pointer entering the title button leaves the scene: Qt sends the
    // view no Leave for its own child, so the view says so itself.
    void entering_the_title_leaves_the_view() {
        Viewport view(StandardView::Top);
        const QSignalSpy left(&view, &Viewport::hover_left);
        QEvent enter(QEvent::Enter);
        QCoreApplication::sendEvent(&view.title_button(), &enter);
        QCOMPARE(left.count(), 1);
    }

    // Reset Camera, from the title menu, puts an orbited camera back where
    // it started.
    void reset_camera_undoes_an_orbit() {
        Viewport view(StandardView::Perspective);
        view.resize(400, 300);
        const auto standard = core::Camera::standard(StandardView::Perspective).view().elements();
        QCOMPARE(view.camera().view().elements(), standard);

        const QPoint from(200, 150);
        const QPoint to(260, 180);
        QMouseEvent press(QEvent::MouseButtonPress, from, view.mapToGlobal(from), Qt::MiddleButton,
                          Qt::MiddleButton, Qt::NoModifier);
        QMouseEvent move(QEvent::MouseMove, to, view.mapToGlobal(to), Qt::NoButton,
                         Qt::MiddleButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, to, view.mapToGlobal(to), Qt::MiddleButton,
                            Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&view, &press);
        QCoreApplication::sendEvent(&view, &move);
        QCoreApplication::sendEvent(&view, &release);
        QVERIFY(view.camera().view().elements() != standard);

        auto* reset = view.title_button().findChild<QAction*>(u"view_reset_camera"_s);
        QVERIFY(reset != nullptr);
        reset->trigger();
        QCOMPARE(view.camera().view().elements(), standard);
    }

    // A view moved into another window gets a new context: it builds its
    // renderer again and uploads the scene into it. Under Valgrind and ASan,
    // the old context's function tables must not be kept alive past it.
    void view_moved_to_another_window_renders_again() {
        QWidget second;
        QWidget first;
        constexpr StandardView kFront = StandardView::Front;
        Viewport& view = make_child<Viewport>(first, kFront);
        view.resize(200, 200);
        first.resize(200, 200);
        first.show();
        QVERIFY(QTest::qWaitForWindowExposed(&first));
        static_cast<void>(view.grabFramebuffer());
        if (!view.renders()) {
#ifdef Q_OS_WIN
            QSKIP("No OpenGL 4.5 core context: GitHub's Windows runners have no GPU");
#else
            QFAIL("No OpenGL 4.5 core context: Mesa's llvmpipe should give one");
#endif
        }
        const Cube cube;
        const std::array scene{cube.item(0, 0, QColor(Qt::yellow))};
        view.set_scene(scene);
        view.zoom_extents();

        second.resize(200, 200);
        second.show();
        QVERIFY(QTest::qWaitForWindowExposed(&second));
        view.setParent(&second);
        view.show();
        const Samples moved = sample(view);
        QVERIFY(view.renders());
        QVERIFY(moved.centre != moved.corner);
    }

    // A move with no button held reports where the cursor is, in which
    // view, and leaving the view says so. None of this needs a context.
    void hover_is_reported() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        Viewport& right = grid.viewport(StandardView::Right);
        std::optional<PickRequest> hovered;
        connect(&grid, &ViewportGrid::hovered, &grid,
                [&hovered](const PickRequest& request) { hovered = request; });
        int left = 0;
        connect(&grid, &ViewportGrid::hover_left, &grid, [&left] { ++left; });

        // Sent to the view, rather than with QTest::mouseMove, which moves
        // the real cursor: on a scaled screen it lands between pixels.
        QMouseEvent move(QEvent::MouseMove, QPointF(50.0, 40.0),
                         right.mapToGlobal(QPointF(50.0, 40.0)), Qt::NoButton, Qt::NoButton,
                         Qt::NoModifier);
        QCoreApplication::sendEvent(&right, &move);
        QTRY_VERIFY(hovered.has_value());
        QCOMPARE(hovered->view, StandardView::Right);
        QCOMPARE(hovered->x, 50.0F);
        QCOMPARE(hovered->y, 40.0F);

        QEvent leave(QEvent::Leave);
        QCoreApplication::sendEvent(&right, &leave);
        QCOMPARE(left, 1);
    }

    // The marker sits on the point it marks, with its text beside it, in
    // the one view it is set in; no point, or no text, takes it, or the
    // text, away.
    void marker_marks_a_point() {
        ViewportGrid grid;
        grid.resize(800, 600);
        grid.show();
        QVERIFY(QTest::qWaitForWindowExposed(&grid));
        const auto marker_of = [&grid](StandardView view) {
            auto* marker = grid.viewport(view).findChild<QLabel*>(u"snap_marker"_s);
            auto* label = grid.viewport(view).findChild<QLabel*>(u"snap_label"_s);
            if (marker == nullptr || label == nullptr) {
                qFatal("A view has no snap marker");
            }
            return std::pair{marker, label};
        };

        // The Top view looks at the origin: it is drawn at the view's centre.
        Viewport& top = grid.viewport(StandardView::Top);
        grid.set_marker(StandardView::Top, core::Point3{0.0, 0.0, 0.0}, u"End"_s);
        const auto [marker, label] = marker_of(StandardView::Top);
        QVERIFY(marker->isVisible());
        const QPoint centre = marker->geometry().center();
        QVERIFY2(std::abs(centre.x() - (top.width() / 2)) <= 1 &&
                     std::abs(centre.y() - (top.height() / 2)) <= 1,
                 qPrintable(u"%1, %2 in %3 × %4"_s.arg(centre.x())
                                .arg(centre.y())
                                .arg(top.width())
                                .arg(top.height())));
        QVERIFY(label->isVisible());
        QCOMPARE(label->text(), u"End"_s);
        QVERIFY(!marker_of(StandardView::Front).first->isVisible());

        grid.set_marker(StandardView::Top, core::Point3{0.0, 0.0, 0.0}, {});
        QVERIFY(marker->isVisible());
        QVERIFY(!label->isVisible());
        grid.clear_marker();
        QVERIFY(!marker->isVisible());

        // A fit, or a new size, moves what the marker's pixel shows.
        grid.set_marker(StandardView::Top, core::Point3{0.0, 0.0, 0.0}, u"End"_s);
        top.zoom_extents();
        QVERIFY(!marker->isVisible());
        QVERIFY(!label->isVisible());
        grid.set_marker(StandardView::Top, core::Point3{0.0, 0.0, 0.0}, u"End"_s);
        grid.resize(700, 500);
        QTRY_VERIFY(!marker->isVisible());
    }

    // A view without an OpenGL 4.5 core context draws nothing, says so, and
    // is destroyed cleanly: the context it never used goes after it. Asking
    // for OpenGL ES gets such a context from Mesa.
    void view_without_a_renderer_is_destroyed_cleanly() {
        {
            Viewport view(StandardView::Top);
            QSurfaceFormat format;
            format.setRenderableType(QSurfaceFormat::OpenGLES);
            format.setVersion(2, 0);
            view.setFormat(format);
            view.resize(200, 200);
            view.show();
            QVERIFY(QTest::qWaitForWindowExposed(&view));
            static_cast<void>(view.grabFramebuffer());
            QVERIFY(!view.renders());
            // The title is set in initializeGL: it proves the context existed
            // and the connection under test was made. It is marked as an
            // error, which the theme draws in the danger colour.
            const QToolButton& title = view.title_button();
#ifdef Q_OS_WIN
            if (!title.text().contains(u"OpenGL 4.5"_s)) {
                QSKIP("Qt made no OpenGL ES context here, so initializeGL never ran");
            }
#endif
            QVERIFY2(title.text().contains(u"needs OpenGL 4.5"_s), qPrintable(title.text()));
            QVERIFY(title.property("error").toBool());
        }
        // Reaching here, with the view gone, is the test: a context left
        // connected to it calls into the destroyed view and Qt aborts.
    }
};

}  // namespace

std::unique_ptr<QObject> make_viewport_tests() { return std::make_unique<ViewportTest>(); }

}  // namespace lilivy::ui::test

#include "viewport_test.moc"
