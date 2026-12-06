// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/viewport.hpp"

#include <QColor>
#include <QImage>
#include <QLabel>
#include <QObject>
#include <QPoint>
#include <QSurfaceFormat>
#include <QTest>
#include <QWidget>

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/ui/make_child.hpp"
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

class ViewportTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // The front view of a fitted cube has the cube in its centre; once the
    // scene is empty, the centre is the clear colour again.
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

        const std::array scene{SceneItem{.mesh = cube(), .colour = QColor(Qt::yellow)}};
        grid.set_scene(scene);
        grid.zoom_extents();
        const Samples drawn = sample(front);
        QCOMPARE(drawn.corner, empty.corner);
        QVERIFY(drawn.centre != drawn.corner);

        grid.set_scene({});
        const Samples cleared = sample(front);
        QCOMPARE(cleared.centre, cleared.corner);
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
        const std::array scene{SceneItem{.mesh = cube(), .colour = QColor(Qt::yellow)}};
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
            // The label is set in initializeGL: it proves the context existed
            // and the connection under test was made.
            const auto* label = view.findChild<QLabel*>();
            QVERIFY(label != nullptr);
#ifdef Q_OS_WIN
            if (!label->text().contains(u"OpenGL 4.5"_s)) {
                QSKIP("Qt made no OpenGL ES context here, so initializeGL never ran");
            }
#endif
            QVERIFY2(label->text().contains(u"needs OpenGL 4.5"_s), qPrintable(label->text()));
        }
        // Reaching here, with the view gone, is the test: a context left
        // connected to it calls into the destroyed view and Qt aborts.
    }
};

}  // namespace

int run_viewport_tests(int argc, char** argv) {
    ViewportTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "viewport_test.moc"
