// SPDX-License-Identifier: GPL-3.0-or-later
// The application's entry point. It catches nothing: our code does not throw
// (CODING_STANDARD.md §3), and an exception from Qt here would be a bug that
// ending the process reports better than any handler could.
#include <kddockwidgets/KDDockWidgets.h>

#include <QApplication>
#include <QtLogging>

#include <expected>
#include <utility>

#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/theme.hpp"

namespace {

using lilivy::core::Millimetres;

// The window's first size, in pixels, before the platform's own placement.
constexpr int kInitialWidth = 1280;
constexpr int kInitialHeight = 800;

// The shape shown until the application can make its own: a 20 × 20 × 10 mm box.
constexpr Millimetres kBoxSide{20.0};
constexpr Millimetres kBoxHeight{10.0};

/// The edit that adds the box to the current layer, or the kernel's reason
/// for having none.
std::expected<lilivy::geometry::Edit, lilivy::geometry::GeometryError> add_box(
    const lilivy::ui::DocumentController& document) {
    return lilivy::geometry::make_box(kBoxSide, kBoxSide, kBoxHeight)
        .and_then([&document](const lilivy::geometry::Shape& shape) {
            return lilivy::geometry::Edit::add_object("Box", document.document().layers().current(),
                                                      shape, lilivy::ui::kDisplayDeflection);
        });
}

}  // namespace

int main(int argc, char** argv) {
    using namespace Qt::StringLiterals;

    QApplication application(argc, argv);
    QApplication::setOrganizationName(u"Lilivy"_s);
    QApplication::setApplicationName(u"Lilivy Jewelry Studio"_s);
    KDDockWidgets::initFrontend(KDDockWidgets::FrontendType::QtWidgets);
    // After the front end, before the first widget.
    lilivy::ui::apply_theme(application);

    // Before the window, which holds a reference to it.
    lilivy::ui::DocumentController document;
    lilivy::ui::MainWindow window(document);

    // Through the undo stack, like any edit: Ctrl+Z takes the box away.
    if (auto box = add_box(document)) {
        document.push(*std::move(box));
        window.viewports().zoom_extents();
    } else {
        qWarning("Cannot build the box: %s", box.error().message.c_str());
    }

    window.resize(kInitialWidth, kInitialHeight);
    window.show();
    return QApplication::exec();
}
