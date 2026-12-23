// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the ui layer: ending a program together with what it started.

#include <QProcess>

namespace lilivy::ui::detail {

/// Has `process`, not started yet, lead a group of its own, which
/// `end_group` ends. Does nothing on Windows, which has no such groups.
void lead_group(QProcess& process);

/// Kills `process` and, on Unix, all of its group: where a script of the
/// user's starts Blender, the Blender under it would go on without the script.
/// Does not wait for them.
void end_group(QProcess& process);

}  // namespace lilivy::ui::detail
