// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// One QtTest class per source file, all in one executable (tests/ui/main.cpp),
// which runs one of them, named with `--suite`, or every one. CTest runs each
// in a process of its own, so `ctest -j` runs them side by side. Each
// returns QTest::qExec's count of failed test functions.

namespace lilivy::ui::test {

int run_command_panel_tests(int argc, char** argv);
int run_geometry_jobs_tests(int argc, char** argv);
int run_gumball_tests(int argc, char** argv);
int run_icons_tests(int argc, char** argv);
int run_layers_panel_tests(int argc, char** argv);
int run_make_child_tests(int argc, char** argv);
int run_properties_panel_tests(int argc, char** argv);
int run_recent_commands_panel_tests(int argc, char** argv);
int run_selection_tests(int argc, char** argv);
int run_settings_tests(int argc, char** argv);
int run_settings_end_to_end_tests(int argc, char** argv);
int run_theme_tests(int argc, char** argv);
int run_main_window_tests(int argc, char** argv);
int run_render_run_tests(int argc, char** argv);
int run_render_order_tests(int argc, char** argv);
int run_render_panel_tests(int argc, char** argv);
int run_render_studio_tests(int argc, char** argv);
int run_ribbon_tests(int argc, char** argv);
int run_view_area_tests(int argc, char** argv);
int run_viewport_tests(int argc, char** argv);

}  // namespace lilivy::ui::test
