// SPDX-License-Identifier: GPL-3.0-or-later
// The ui tests' entry point: one QApplication, with KDDockWidgets' widgets
// frontend, for every suite.
//
// Every suite gets the same command line, so QtTest's options are not split
// between them: a test function named there is unknown to the other suites,
// which report it as a failure, and an `-o` file is rewritten by each suite
// in turn. Run the whole executable.
//
// Settings (`QSettings`, the Osnap bar's) go to an INI file in a temporary
// folder, removed at exit: a test run neither reads nor writes the user's.
//
// On Linux, under CTest, each run has an X display of its own
// (own_display.hpp).
#include <kddockwidgets/KDDockWidgets.h>

#include <QApplication>
#include <QSettings>
#include <QTemporaryDir>

#include "lilivy/ui/theme.hpp"
#include "own_display.hpp"
#include "suites.hpp"

int main(int argc, char** argv) {
    using namespace Qt::StringLiterals;

    // Before the application, which connects to it, and gone after it.
    const lilivy::ui::test::OwnDisplay display;
    QApplication application(argc, argv);
    QApplication::setOrganizationName(u"Lilivy Tests"_s);
    QApplication::setApplicationName(u"lilivy_ui_tests"_s);
    const QTemporaryDir settings;
    if (!settings.isValid()) {
        qFatal("Cannot make a folder for the tests' settings");
    }
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    KDDockWidgets::initFrontend(KDDockWidgets::FrontendType::QtWidgets);
    // Themed as the application is: the tests see what a user sees.
    lilivy::ui::apply_theme(application);

    int failures = 0;
    failures += lilivy::ui::test::run_make_child_tests(argc, argv);
    failures += lilivy::ui::test::run_main_window_tests(argc, argv);
    failures += lilivy::ui::test::run_viewport_tests(argc, argv);
    failures += lilivy::ui::test::run_view_area_tests(argc, argv);
    failures += lilivy::ui::test::run_layers_panel_tests(argc, argv);
    failures += lilivy::ui::test::run_properties_panel_tests(argc, argv);
    failures += lilivy::ui::test::run_command_panel_tests(argc, argv);
    failures += lilivy::ui::test::run_selection_tests(argc, argv);
    failures += lilivy::ui::test::run_gumball_tests(argc, argv);
    failures += lilivy::ui::test::run_theme_tests(argc, argv);
    failures += lilivy::ui::test::run_icons_tests(argc, argv);
    failures += lilivy::ui::test::run_ribbon_tests(argc, argv);
    failures += lilivy::ui::test::run_recent_commands_panel_tests(argc, argv);
    return failures == 0 ? 0 : 1;
}
