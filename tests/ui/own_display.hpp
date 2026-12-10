// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QProcess>

namespace lilivy::ui::test {

// A virtual X display of the test process's own, on Linux, when the
// environment asks for one (LILIVY_UI_TESTS_OWN_DISPLAY=1, which
// tests/CMakeLists.txt sets for the ui tests): an Xvfb server, started
// before QApplication connects to it, through DISPLAY.
//
// Input focus and the pointer belong to an X server, not to a process, so
// ui tests that share a display take focus from each other when CTest runs
// them side by side, and a test that waits for its window to become active
// fails. A display each keeps them apart. Without the variable, and on
// other systems, it does nothing, and the tests use the caller's display.
//
// The server is started with -terminate: it ends when its last client,
// the test's QApplication, disconnects, so construct this before the
// QApplication and destroy it after.
class OwnDisplay {
public:
    OwnDisplay();
    ~OwnDisplay();

    OwnDisplay(const OwnDisplay&) = delete;
    OwnDisplay& operator=(const OwnDisplay&) = delete;
    OwnDisplay(OwnDisplay&&) = delete;
    OwnDisplay& operator=(OwnDisplay&&) = delete;

private:
    QProcess server_;
};

}  // namespace lilivy::ui::test
