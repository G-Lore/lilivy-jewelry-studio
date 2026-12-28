// SPDX-License-Identifier: GPL-3.0-or-later
// The ui tests' entry point: one QApplication, with KDDockWidgets' widgets
// frontend, for the suites the command line asks for.
//
// `--suite <name>`, first on the command line, runs that suite alone, and
// the rest of the command line is that suite's: QtTest's options work as
// documented, a test function named there included. CTest runs every suite
// so, each in a process of its own (tests/CMakeLists.txt), which lets
// `ctest -j` run them side by side.
//
// `--shard <index>/<count>`, right after the suite's name, runs only that
// share of the suite's test functions: every <count>th one, in the order they
// are declared, from number <index>, counted from 0. The <count> shards
// together run every function once. CTest runs the longest suites so. A
// shard that is out of range, or that no function falls to, is an error, not
// a pass. Name no test function after it: QtTest would add it to the share.
//
// Without `--suite`, every suite runs, in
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
#include <QByteArray>
#include <QMetaMethod>
#include <QMetaObject>
#include <QObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <system_error>
#include <vector>

#include "lilivy/ui/language.hpp"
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
    Suite{"tool_panel", &lilivy::ui::test::make_tool_panel_tests},
    Suite{"icons", &lilivy::ui::test::make_icons_tests},
    Suite{"language", &lilivy::ui::test::make_language_tests},
    Suite{"language_fit", &lilivy::ui::test::make_language_fit_tests},
    Suite{"render_run", &lilivy::ui::test::make_render_run_tests},
    Suite{"render_order", &lilivy::ui::test::make_render_order_tests},
    Suite{"render_panel", &lilivy::ui::test::make_render_panel_tests},
    Suite{"render_studio", &lilivy::ui::test::make_render_studio_tests},
    Suite{"ribbon", &lilivy::ui::test::make_ribbon_tests},
    Suite{"recent_commands_panel", &lilivy::ui::test::make_recent_commands_panel_tests},
    Suite{"window_frame", &lilivy::ui::test::make_window_frame_tests},
};

constexpr std::string_view kSuiteOption = "--suite";
constexpr std::string_view kShardOption = "--shard";

struct Shard {
    int index;
    int count;
};

/// `text` as a whole number, or nothing.
std::optional<int> number(std::string_view text) {
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

/// The shard `<index>/<count>` says, or nothing unless 0 <= index < count.
std::optional<Shard> shard_from(std::string_view text) {
    const std::size_t slash = text.find('/');
    if (slash == std::string_view::npos) {
        return std::nullopt;
    }
    const std::optional<int> index = number(text.substr(0, slash));
    const std::optional<int> count = number(text.substr(slash + 1));
    if (!index || !count || *index < 0 || *index >= *count) {
        return std::nullopt;
    }
    return Shard{*index, *count};
}

/// The names of the test functions of `test`, in the order they are declared:
/// its private slots without parameters, but for the functions QtTest calls
/// around them and the `_data` ones. A slot counted here that QtTest does not
/// take for a test function fails the run ("Function not found"), so the two
/// cannot come to differ in silence.
std::vector<QByteArray> test_functions(const QObject& test) {
    constexpr std::array<std::string_view, 4> kAround{"initTestCase", "cleanupTestCase", "init",
                                                      "cleanup"};
    std::vector<QByteArray> names;
    const QMetaObject& type = *test.metaObject();
    for (int i = 0; i < type.methodCount(); ++i) {
        const QMetaMethod method = type.method(i);
        const QByteArray name = method.name();
        if (method.methodType() == QMetaMethod::Slot && method.access() == QMetaMethod::Private &&
            method.parameterCount() == 0 && !name.endsWith("_data") &&
            std::ranges::find(kAround, std::string_view{name}) == kAround.end()) {
            names.push_back(name);
        }
    }
    return names;
}

/// Runs `suite` with `arguments`, the program's name first; the number of its
/// test functions that failed.
int run(const Suite& suite, std::span<char*> arguments) {
    const std::unique_ptr<QObject> test = suite.make();
    return QTest::qExec(test.get(), static_cast<int>(arguments.size()), arguments.data());
}

/// Runs the test functions of `suite` that fall to `shard`, with `arguments`;
/// 0 when every one passed.
int run_shard(const Suite& suite, Shard shard, std::span<char*> arguments) {
    const std::unique_ptr<QObject> test = suite.make();
    std::vector<QByteArray> functions = test_functions(*test);
    std::vector<char*> rest{arguments.begin(), arguments.end()};
    const std::size_t given = rest.size();
    for (auto i = static_cast<std::size_t>(shard.index); i < functions.size();
         i += static_cast<std::size_t>(shard.count)) {
        rest.push_back(functions[i].data());
    }
    // With no function named, QtTest would run every one.
    if (rest.size() == given) {
        qCritical("Shard %d of %d has no test function: the suite has %zu", shard.index,
                  shard.count, functions.size());
        return 2;
    }
    return QTest::qExec(test.get(), static_cast<int>(rest.size()), rest.data()) == 0 ? 0 : 1;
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
            const bool sharded = arguments.size() > 3 && arguments[3] == kShardOption;
            // The program's name, then what follows the suite's name, and the
            // shard's.
            std::vector<char*> rest{arguments[0]};
            const std::size_t taken = std::min<std::size_t>(sharded ? 5 : 3, arguments.size());
            rest.insert(rest.end(), arguments.begin() + static_cast<std::ptrdiff_t>(taken),
                        arguments.end());
            if (!sharded) {
                return run(suite, rest) == 0 ? 0 : 1;
            }
            const std::optional<Shard> shard =
                arguments.size() > 4 ? shard_from(arguments[4]) : std::nullopt;
            if (!shard) {
                qCritical("--shard needs <index>/<count>, with the index from 0 to count - 1");
                return 2;
            }
            return run_shard(suite, *shard, rest);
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
    // In English whatever the machine's language, as the texts tested are.
    lilivy::ui::install_language(application, lilivy::ui::Language::English);
    KDDockWidgets::initFrontend(KDDockWidgets::FrontendType::QtWidgets);
    // Themed as the application is: the tests see what a user sees.
    lilivy::ui::apply_theme(application);

    // QApplication has taken its own options out of argc and argv.
    return run(std::span<char*>(argv, static_cast<std::size_t>(argc)));
}
