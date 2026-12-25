// SPDX-License-Identifier: GPL-3.0-or-later
// The ui tests' entry point: one QApplication, with KDDockWidgets' widgets
// frontend, for the suites the command line asks for.
//
// `--suite <name>`, first on the command line, runs that suite alone, and
// the rest of the command line is that suite's: QtTest's options work as
// documented, a test function named there included. CTest runs every suite
// so, each in a process of its own (tests/CMakeLists.txt), which lets
// `ctest -j` run them side by side. Without `--suite`, every suite runs, in
// one process, with the same command line, so QtTest's options are not
// split between them: a test function named there is unknown to the other
// suites, which report it as a failure, and an `-o` file is rewritten by
// each suite in turn.
//
// Settings (`QSettings`, the Osnap bar's) go to an INI file in a temporary
// folder, removed at exit: a test run neither reads nor writes the user's,
// and processes run side by side share none.
//
// On Linux, under CTest, each run has an X display of its own
// (own_display.hpp).
#include <kddockwidgets/KDDockWidgets.h>

#include <QApplication>
#include <QObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QtLogging>

#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "lilivy/ui/theme.hpp"
#include "own_display.hpp"
#include "suites.hpp"

namespace {

struct Suite {
    std::string_view name;
    std::unique_ptr<QObject> (*make)();
};

// Every suite, by the name `--suite` takes, which is its source file's name
// without `_test.cpp`. tests/CMakeLists.txt's lilivy_ui_suites is the one list
// of them: it compiles each suite's file and registers its CTest test. A row
// here for a suite not in that list does not link; a suite there with no row
// here fails its test.
constexpr std::array kSuites{
    Suite{"make_child", &lilivy::ui::test::make_make_child_tests},
    Suite{"main_window", &lilivy::ui::test::make_main_window_tests},
    Suite{"viewport", &lilivy::ui::test::make_viewport_tests},
    Suite{"view_area", &lilivy::ui::test::make_view_area_tests},
    Suite{"layers_panel", &lilivy::ui::test::make_layers_panel_tests},
    Suite{"properties_panel", &lilivy::ui::test::make_properties_panel_tests},
    Suite{"command_panel", &lilivy::ui::test::make_command_panel_tests},
    Suite{"selection", &lilivy::ui::test::make_selection_tests},
    Suite{"gumball", &lilivy::ui::test::make_gumball_tests},
    Suite{"geometry_jobs", &lilivy::ui::test::make_geometry_jobs_tests},
    Suite{"settings", &lilivy::ui::test::make_settings_tests},
    Suite{"settings_end_to_end", &lilivy::ui::test::make_settings_end_to_end_tests},
    Suite{"theme", &lilivy::ui::test::make_theme_tests},
    Suite{"icons", &lilivy::ui::test::make_icons_tests},
    Suite{"render_run", &lilivy::ui::test::make_render_run_tests},
    Suite{"render_order", &lilivy::ui::test::make_render_order_tests},
    Suite{"render_panel", &lilivy::ui::test::make_render_panel_tests},
    Suite{"render_studio", &lilivy::ui::test::make_render_studio_tests},
    Suite{"ribbon", &lilivy::ui::test::make_ribbon_tests},
    Suite{"recent_commands_panel", &lilivy::ui::test::make_recent_commands_panel_tests},
};

constexpr std::string_view kSuiteOption = "--suite";

/// Runs `suite` with `arguments`, the program's name first; the number of its
/// test functions that failed.
int run(const Suite& suite, std::span<char*> arguments) {
    const std::unique_ptr<QObject> test = suite.make();
    return QTest::qExec(test.get(), static_cast<int>(arguments.size()), arguments.data());
}

/// Runs the suite `--suite` names with the rest of the command line, or
/// every suite with all of it; 0 when every test function passed.
int run(std::span<char*> arguments) {
    if (arguments.size() < 2 || arguments[1] != kSuiteOption) {
        int failures = 0;
        for (const Suite& suite : kSuites) {
            failures += run(suite, arguments);
        }
        return failures == 0 ? 0 : 1;
    }
    if (arguments.size() < 3) {
        qCritical("--suite needs a suite's name");
        return 2;
    }
    const std::string_view name = arguments[2];
    for (const Suite& suite : kSuites) {
        if (suite.name == name) {
            // The program's name, then what follows the suite's name.
            std::vector<char*> rest{arguments[0]};
            rest.insert(rest.end(), arguments.begin() + 3, arguments.end());
            return run(suite, rest) == 0 ? 0 : 1;
        }
    }
    qCritical("No ui test suite is named \"%.*s\". The suites:", static_cast<int>(name.size()),
              name.data());
    for (const Suite& suite : kSuites) {
        qCritical("  %.*s", static_cast<int>(suite.name.size()), suite.name.data());
    }
    return 2;
}

}  // namespace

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

    // QApplication has taken its own options out of argc and argv.
    return run(std::span<char*>(argv, static_cast<std::size_t>(argc)));
}
