// SPDX-License-Identifier: GPL-3.0-or-later
// The ui tests' entry point: one QApplication, with KDDockWidgets' widgets
// frontend, for every suite.
//
// Every suite gets the same command line, so QtTest's options are not split
// between them: a test function named there is unknown to the other suites,
// which report it as a failure, and an `-o` file is rewritten by each suite
// in turn. Run the whole executable.
#include <kddockwidgets/KDDockWidgets.h>

#include <QApplication>

#include "suites.hpp"

int main(int argc, char** argv) {
    const QApplication application(argc, argv);
    KDDockWidgets::initFrontend(KDDockWidgets::FrontendType::QtWidgets);

    int failures = 0;
    failures += lilivy::ui::test::run_make_child_tests(argc, argv);
    failures += lilivy::ui::test::run_main_window_tests(argc, argv);
    failures += lilivy::ui::test::run_viewport_tests(argc, argv);
    failures += lilivy::ui::test::run_layers_panel_tests(argc, argv);
    failures += lilivy::ui::test::run_command_panel_tests(argc, argv);
    failures += lilivy::ui::test::run_selection_tests(argc, argv);
    return failures == 0 ? 0 : 1;
}
