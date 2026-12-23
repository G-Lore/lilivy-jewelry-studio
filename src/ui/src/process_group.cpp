// SPDX-License-Identifier: GPL-3.0-or-later
#include "process_group.hpp"

#include <QProcess>
#include <QtTypes>

#include <csignal>

namespace lilivy::ui::detail {

#ifdef Q_OS_UNIX

void lead_group(QProcess& process) {
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
}

void end_group(QProcess& process) {
    // The leader of a session leads a group with its number too. It has none
    // for a moment after the start, and then the second kill is what ends it.
    if (const qint64 leader = process.processId(); leader > 0) {
        ::kill(static_cast<pid_t>(-leader), SIGKILL);
    }
    process.kill();
}

#else

void lead_group(QProcess& /*process*/) {}

void end_group(QProcess& process) { process.kill(); }

#endif

}  // namespace lilivy::ui::detail
