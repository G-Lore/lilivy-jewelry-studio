// SPDX-License-Identifier: GPL-3.0-or-later
// The application's entry point. It catches nothing: our code does not throw
// (CODING_STANDARD.md §3), and an exception from Qt here would be a bug that
// ending the process reports better than any handler could.
#include <kddockwidgets/KDDockWidgets.h>

#include <QApplication>

#include "lilivy/ui/main_window.hpp"

namespace {

// The window's first size, in pixels, before the platform's own placement.
constexpr int kInitialWidth = 1280;
constexpr int kInitialHeight = 800;

}  // namespace

int main(int argc, char** argv) {
    using namespace Qt::StringLiterals;

    const QApplication application(argc, argv);
    QApplication::setApplicationName(u"Lilivy Jewelry Studio"_s);
    KDDockWidgets::initFrontend(KDDockWidgets::FrontendType::QtWidgets);

    lilivy::ui::MainWindow window;
    window.resize(kInitialWidth, kInitialHeight);
    window.show();
    return QApplication::exec();
}
