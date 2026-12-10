// SPDX-License-Identifier: GPL-3.0-or-later
// OwnDisplay on Linux: an Xvfb server per test process (own_display.hpp).
#include <QByteArray>
#include <QCoreApplication>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QtEnvironmentVariables>
#include <QtLogging>

#include <sys/prctl.h>

#include <csignal>

#include "own_display.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

// Display numbers are tried from 1000 + the process id modulo 4000, one
// after another: far above :0, where a desktop's display lives (WSLg's
// included), so a program started during a test run never lands in a
// test's server. A number another server holds fails at once.
constexpr qint64 kFirstDisplay = 1000;
constexpr qint64 kDisplays = 4000;
constexpr int kAttempts = 64;
// How long a server may take to start, and to end once its client is gone.
constexpr int kReadyMs = 20000;
constexpr int kEndMs = 5000;

/// Starts Xvfb on display `display`; true once it accepts connections.
bool start_on(QProcess& server, qint64 display) {
    const QByteArray number = QByteArray::number(display);
    // -displayfd 1 has the server write its number on its output when it is
    // ready, and exit instead if the number is taken. -nolisten unix keeps
    // it to an abstract socket: under WSLg the socket folder is read-only.
    server.setStandardErrorFile(QProcess::nullDevice());
    // -terminate ends the server once its client has come and gone; a test
    // that dies before its QApplication connects would leave it running,
    // holding its number. The kernel ends it with the test instead.
    server.setChildProcessModifier([] { prctl(PR_SET_PDEATHSIG, SIGTERM); });
    server.start(u"Xvfb"_s, {u":"_s + QString::fromLatin1(number), u"-displayfd"_s, u"1"_s,
                             u"-terminate"_s, u"-nolisten"_s, u"tcp"_s, u"-nolisten"_s, u"unix"_s,
                             u"-screen"_s, u"0"_s, u"1280x1024x24"_s});
    if (!server.waitForStarted(kReadyMs)) {
        return false;
    }
    while (!server.canReadLine() && server.waitForReadyRead(kReadyMs)) {
    }
    if (server.canReadLine() && server.readLine().trimmed() == number) {
        return true;
    }
    server.kill();
    server.waitForFinished(kEndMs);
    return false;
}

}  // namespace

OwnDisplay::OwnDisplay() {
    if (qEnvironmentVariable("LILIVY_UI_TESTS_OWN_DISPLAY") != u"1"_s) {
        return;
    }
    const qint64 first = kFirstDisplay + (QCoreApplication::applicationPid() % kDisplays);
    for (int attempt = 0; attempt < kAttempts; ++attempt) {
        const qint64 display = first + attempt;
        if (start_on(server_, display)) {
            qputenv("DISPLAY", ":" + QByteArray::number(display));
            return;
        }
    }
    qFatal(
        "No Xvfb server would start for the ui tests on :%lld to :%lld;"
        " `Xvfb :%lld -displayfd 1 -nolisten unix` shows why.",
        first, first + kAttempts - 1, first);
}

OwnDisplay::~OwnDisplay() {
    if (server_.state() == QProcess::NotRunning) {
        return;
    }
    // -terminate: the server ends once the QApplication has disconnected.
    if (!server_.waitForFinished(kEndMs)) {
        server_.terminate();
        server_.waitForFinished(kEndMs);
    }
}

}  // namespace lilivy::ui::test
