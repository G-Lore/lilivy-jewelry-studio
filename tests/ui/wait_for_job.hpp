// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QTest>

#include <chrono>

#include "lilivy/ui/document_controller.hpp"

namespace lilivy::ui::test {

/// Handles events until no job runs on `controller`'s worker, the last one
/// landed or failed: true then, false if `timeout` passed first. The
/// timeout is explicit and long because QtTest's own waits (`QTRY_*`,
/// `QSignalSpy::wait`) give up after 5 s, which a boolean under Valgrind
/// outlasts. A test never asserts how long a job took.
inline bool wait_for_job(DocumentController& controller,
                         std::chrono::milliseconds timeout = std::chrono::hours{1}) {
    return QTest::qWaitFor([&controller] { return !controller.busy(); },
                           static_cast<int>(timeout.count()));
}

}  // namespace lilivy::ui::test
