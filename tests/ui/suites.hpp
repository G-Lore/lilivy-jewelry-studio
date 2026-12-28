// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// One QtTest class per source file, all in one executable (tests/ui/main.cpp),
// which runs one of them, named with `--suite`, or every one. CTest runs each
// in a process of its own, so `ctest -j` runs them side by side. Each
// function here makes one suite's test object, for main to run.
#include <QObject>

#include <memory>

namespace lilivy::ui::test {

std::unique_ptr<QObject> make_command_panel_tests();
std::unique_ptr<QObject> make_geometry_jobs_tests();
std::unique_ptr<QObject> make_gumball_tests();
std::unique_ptr<QObject> make_icons_tests();
std::unique_ptr<QObject> make_language_tests();
std::unique_ptr<QObject> make_language_fit_tests();
std::unique_ptr<QObject> make_layers_panel_tests();
std::unique_ptr<QObject> make_make_child_tests();
std::unique_ptr<QObject> make_properties_panel_tests();
std::unique_ptr<QObject> make_recent_commands_panel_tests();
std::unique_ptr<QObject> make_selection_tests();
std::unique_ptr<QObject> make_settings_tests();
std::unique_ptr<QObject> make_settings_end_to_end_tests();
std::unique_ptr<QObject> make_theme_tests();
std::unique_ptr<QObject> make_tool_panel_tests();
std::unique_ptr<QObject> make_main_window_tests();
std::unique_ptr<QObject> make_render_run_tests();
std::unique_ptr<QObject> make_render_order_tests();
std::unique_ptr<QObject> make_render_panel_tests();
std::unique_ptr<QObject> make_render_studio_tests();
std::unique_ptr<QObject> make_ribbon_tests();
std::unique_ptr<QObject> make_view_area_tests();
std::unique_ptr<QObject> make_viewport_tests();
std::unique_ptr<QObject> make_window_frame_tests();

}  // namespace lilivy::ui::test
