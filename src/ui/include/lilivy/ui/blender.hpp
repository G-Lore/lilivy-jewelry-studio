// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

#include <expected>

#include "lilivy/render/progress.hpp"

namespace lilivy::ui {

/// The setting (`QSettings`) that names the Blender to render with, for a
/// user who has it somewhere of their own, or several. Empty or missing:
/// Lilivy looks for one.
inline constexpr auto kBlenderSetting = "render/blender";

/// A Blender that ran, said its version, and is new enough to render with.
struct Blender {
    QString path;  ///< All of it: it does not depend on the current folder.
    render::BlenderVersion version;
};

/// Where a Blender may be.
struct BlenderPlaces {
    QString setting;       ///< What the setting names; empty if nothing.
    QString variable;      ///< What `LILIVY_BLENDER` names; empty if nothing.
    QString on_path;       ///< The first on `PATH`; empty if none.
    QStringList installs;  ///< Those in the usual install folders, the newest first.
};

/// Where a Blender may be on this computer. Reads the settings, the
/// environment and the names of some folders, and starts nothing.
[[nodiscard]] BlenderPlaces blender_places();

/// Asks the program at `path` for its version: a Blender new enough to
/// render with, or why it is not one, for a person to read.
///
/// The program is started and waited for: a second or two, and half a minute
/// at most, so not on the UI thread; any thread will do.
/// A name with no folder is looked for on `PATH`. Blender's launcher for
/// Windows stands for the `blender.exe` beside it, and a script (`.bat`,
/// `.cmd`) is refused there: ending either would leave the Blender it started
/// running.
[[nodiscard]] std::expected<Blender, QString> check_blender(const QString& path);

/// The Blender to render with, or why there is none.
///
/// What the setting names, or without it what `LILIVY_BLENDER` names, was
/// chosen, so it is that one or none: another in its place would be a render
/// by a program the user did not ask for. With neither, it is the first of
/// the one on `PATH` and the installed ones that is new enough: a
/// distribution's older Blender does not hide a newer one beside it.
///
/// It starts each program it tries (`check_blender`), so not on the UI
/// thread.
[[nodiscard]] std::expected<Blender, QString> find_blender(
    const BlenderPlaces& places = blender_places());

}  // namespace lilivy::ui
