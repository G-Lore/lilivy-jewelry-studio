// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QApplication>
#include <QCoreApplication>
#include <QString>
#include <QTest>
#include <QTimer>
#include <QWidget>

#include <chrono>
#include <expected>
#include <span>
#include <thread>

#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/geometry_jobs.hpp"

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

/// Starts a job on `controller`'s worker that only a cancel ends: whether it
/// started.
inline bool start_endless_job(DocumentController& controller) {
    return controller.jobs().start(
        QStringLiteral("Endless"), {},
        [](std::span<const JobInput> /*inputs*/, const geometry::Interrupt& interrupt)
            -> std::expected<Landing, geometry::GeometryError> {
            while (!interrupt.stopped()) {
                std::this_thread::yield();
            }
            return std::unexpected(geometry::GeometryError{
                .kind = geometry::GeometryErrorKind::Cancelled,
                .message = core::Message::verbatim("the job was cancelled")});
        });
}

/// Runs `act`, and closes the dialog it opens, if any: whether it opened one.
template <typename Act>
bool opens_a_dialog(const Act& act) {
    bool opened = false;
    QTimer::singleShot(0, [&opened] {
        if (QWidget* const dialog = QApplication::activeModalWidget()) {
            opened = true;
            dialog->close();
        }
    });
    act();
    QCoreApplication::processEvents();  // The timer, if nothing else ran it.
    return opened;
}

}  // namespace lilivy::ui::test
