// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// One QtTest class per source file, all run by one executable (tests/ui/
// main.cpp): one process keeps a Valgrind run to a single Qt start-up. Each
// returns QTest::qExec's count of failed test functions.

namespace lilivy::ui::test {

int run_command_panel_tests(int argc, char** argv);
int run_gumball_tests(int argc, char** argv);
int run_icons_tests(int argc, char** argv);
int run_layers_panel_tests(int argc, char** argv);
int run_make_child_tests(int argc, char** argv);
int run_properties_panel_tests(int argc, char** argv);
int run_recent_commands_panel_tests(int argc, char** argv);
int run_selection_tests(int argc, char** argv);
int run_theme_tests(int argc, char** argv);
int run_main_window_tests(int argc, char** argv);
int run_ribbon_tests(int argc, char** argv);
int run_view_area_tests(int argc, char** argv);
int run_viewport_tests(int argc, char** argv);

}  // namespace lilivy::ui::test
