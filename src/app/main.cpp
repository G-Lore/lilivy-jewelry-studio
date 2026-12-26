// SPDX-License-Identifier: GPL-3.0-or-later
// The application's entry point. It catches nothing: our code does not throw
// (CODING_STANDARD.md §3), and an exception from Qt here would be a bug that
// ending the process reports better than any handler could.
#include <kddockwidgets/KDDockWidgets.h>

#include <QApplication>
#include <QLocale>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QtLogging>

#include <optional>

#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/file_path.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/language.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/theme.hpp"

namespace {

// The window's first size, in pixels, before the platform's own placement.
constexpr int kInitialWidth = 1280;
constexpr int kInitialHeight = 800;

}  // namespace

int main(int argc, char** argv) {
    using namespace Qt::StringLiterals;

    QApplication application(argc, argv);
    QApplication::setOrganizationName(u"Lilivy"_s);
    QApplication::setApplicationName(u"Lilivy Jewelry Studio"_s);
    // Before the first widget: a text already shown is not translated again.
    lilivy::ui::install_language(application,
                                 lilivy::ui::kept_language(QLocale::system().uiLanguages()));
    KDDockWidgets::initFrontend(KDDockWidgets::FrontendType::QtWidgets);
    // After the front end, before the first widget.
    lilivy::ui::apply_theme(application);
    QApplication::setWindowIcon(lilivy::ui::application_icon());

    // Before the window, which holds a reference to it. The document starts
    // empty, as File > New leaves it.
    lilivy::ui::DocumentController document;
    lilivy::ui::MainWindow window(document);

    window.resize(kInitialWidth, kInitialHeight);
    window.show();
    // `lilivy <file>`. Once the window is up, whose views are fitted to it.
    if (const auto file = lilivy::ui::design_argument(QApplication::arguments())) {
        QTimer::singleShot(0, &window, [&window, path = *file] { window.open_from(path); });
    }
    // Started again only once the window has closed, with nothing left to ask.
    std::optional<QStringList> again;
    QObject::connect(&window, &lilivy::ui::MainWindow::restart_asked, &window,
                     [&again](const QString& file) {
                         again = file.isEmpty() ? QStringList{} : QStringList{file};
                     });
    const int code = QApplication::exec();
    if (again && !QProcess::startDetached(QApplication::applicationFilePath(), *again)) {
        qWarning("Lilivy could not be started again");
    }
    return code;
}
