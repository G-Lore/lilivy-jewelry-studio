// SPDX-License-Identifier: GPL-3.0-or-later
// The application's entry point. It catches nothing: our code does not throw
// (CODING_STANDARD.md §3), and an exception from Qt here would be a bug that
// ending the process reports better than any handler could.
#include <kddockwidgets/KDDockWidgets.h>

#include <QApplication>
#include <QColor>
#include <QtLogging>

#include <array>
#include <expected>
#include <utility>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/tessellate.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"

namespace {

using lilivy::core::Millimetres;

// The window's first size, in pixels, before the platform's own placement.
constexpr int kInitialWidth = 1280;
constexpr int kInitialHeight = 800;

// The shape shown until the application can make its own: a 20 × 20 × 10 mm
// box, triangulated to within 0.01 mm.
constexpr Millimetres kBoxSide{20.0};
constexpr Millimetres kBoxHeight{10.0};
constexpr Millimetres kDeflection{0.01};

/// The box's mesh, or the kernel's reason for having none.
std::expected<lilivy::core::Mesh, lilivy::geometry::GeometryError> box_mesh() {
    return lilivy::geometry::make_box(kBoxSide, kBoxSide, kBoxHeight)
        .and_then([](const lilivy::geometry::Shape& shape) {
            return lilivy::geometry::tessellate(shape, kDeflection);
        });
}

}  // namespace

int main(int argc, char** argv) {
    using namespace Qt::StringLiterals;

    const QApplication application(argc, argv);
    QApplication::setApplicationName(u"Lilivy Jewelry Studio"_s);
    KDDockWidgets::initFrontend(KDDockWidgets::FrontendType::QtWidgets);

    lilivy::ui::MainWindow window;
    auto& grid = lilivy::ui::make_child<lilivy::ui::ViewportGrid>(window);
    window.set_central(grid);

    if (auto mesh = box_mesh()) {
        const QColor gold{212, 175, 55};  // yellow gold
        const std::array scene{lilivy::ui::SceneItem{.mesh = *std::move(mesh), .colour = gold}};
        grid.set_scene(scene);
        grid.zoom_extents();
    } else {
        qWarning("Cannot build the box: %s", mesh.error().message.c_str());
    }

    window.resize(kInitialWidth, kInitialHeight);
    window.show();
    return QApplication::exec();
}
