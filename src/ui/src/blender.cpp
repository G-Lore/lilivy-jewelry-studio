// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/blender.hpp"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QIODevice>
#include <QList>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QVersionNumber>
#include <QtTypes>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <expected>
#include <optional>
#include <ranges>
#include <string_view>
#include <utility>
#include <vector>

#include "lilivy/render/progress.hpp"
#include "lilivy/ui/file_path.hpp"
#include "process_group.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// How long a program has to say its version. Blender's first start after an
/// install took 3.2 s on Windows, and a virus scanner can make it longer.
constexpr std::chrono::milliseconds kVersionLimit = std::chrono::seconds{30};

#ifdef Q_OS_WIN
constexpr auto kProgram = "blender.exe"_L1;
#else
constexpr auto kProgram = "blender"_L1;
#endif

/// What this file says to the user, in a context lupdate sees.
struct Texts {
    Q_DECLARE_TR_FUNCTIONS(lilivy::ui::Blender)
};

QString in_words(const render::BlenderVersion& version) {
    return u"%1.%2.%3"_s.arg(version.major).arg(version.minor).arg(version.patch);
}

/// The oldest Blender we render with, as a person says it: 5.3.
QString oldest() {
    return u"%1.%2"_s.arg(render::kMinimumBlender.major).arg(render::kMinimumBlender.minor);
}

/// The folders Blender is installed in, each version in one of its own: by
/// its installer on Windows, and by hand, from its archive, on Linux, where
/// /opt and the home folder are the custom.
QStringList install_roots() {
#ifdef Q_OS_WIN
    const QString programs = qEnvironmentVariable("ProgramFiles");
    return programs.isEmpty() ? QStringList{} : QStringList{programs + u"/Blender Foundation"_s};
#else
    return {u"/opt"_s, QDir::homePath() + u"/opt"_s, QDir::homePath()};
#endif
}

/// Every Blender in `roots`, one to a folder named for it, the newest first
/// by the number in the folder's name ("Blender 5.3",
/// "blender-5.3.1-linux-x64").
QStringList installs_in(const QStringList& roots) {
    static const QRegularExpression number{uR"(\d+(\.\d+)*)"_s};
    std::vector<std::pair<QVersionNumber, QString>> found;
    for (const QString& root : roots) {
        const auto folders = QDir(root).entryInfoList(
            {u"blender*"_s}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo& folder : folders) {
            const QFileInfo program(QDir(folder.filePath()).filePath(kProgram));
            if (program.isFile() && program.isExecutable()) {
                found.emplace_back(
                    QVersionNumber::fromString(number.match(folder.fileName()).captured()),
                    program.filePath());
            }
        }
    }
    std::ranges::stable_sort(found, [](const auto& lhs, const auto& rhs) {
        return QVersionNumber::compare(lhs.first, rhs.first) > 0;
    });
    QStringList paths;
    for (const auto& [version, path] : found) {
        paths.append(path);
    }
    return paths;
}

/// The program to start for `path`, with all of its path, so that the one
/// checked is the one run, whatever the current folder is by then. A name
/// with no folder is looked for on `PATH`, as a command is, and nowhere else:
/// empty if it is not there. For Blender's
/// launcher it is the Blender beside it: the launcher starts Blender as a
/// process of its own, passes on nothing it prints, and leaves it running when
/// it is ended.
QString program_for(const QString& path) {
    const bool is_name = !path.contains(u'/') && !path.contains(QDir::separator());
    const QString found = is_name ? QStandardPaths::findExecutable(path) : QString();
    if (is_name && found.isEmpty()) {
        return {};
    }
    const QFileInfo file(is_name ? found : path);
    if (file.completeBaseName().compare("blender-launcher"_L1, Qt::CaseInsensitive) == 0) {
        return file.absoluteDir().filePath(kProgram);
    }
    return file.absoluteFilePath();
}

/// The version in what a program printed, on whichever line it is: a driver
/// or a loader may have complained before.
std::optional<render::BlenderVersion> version_in(const QByteArray& printed) {
    const QList<QByteArray> lines = printed.split('\n');
    const auto versions = lines | std::views::transform([](const QByteArray& line) {
                              return render::parse_version(std::string_view(
                                  line.constData(), static_cast<std::size_t>(line.size())));
                          });
    const auto found = std::ranges::find_if(
        versions,
        [](const std::optional<render::BlenderVersion>& version) { return version.has_value(); });
    return found == versions.end() ? std::nullopt : *found;
}

}  // namespace

BlenderPlaces blender_places() {
    return {.setting = QSettings{}.value(kBlenderSetting).toString(),
            .variable = qEnvironmentVariable("LILIVY_BLENDER"),
            .on_path = QStandardPaths::findExecutable(u"blender"_s),
            .installs = installs_in(install_roots())};
}

std::expected<Blender, QString> check_blender(const QString& path) {
    const QString program = program_for(path);
    if (program.isEmpty()) {
        return std::unexpected(Texts::tr("There is no program called \"%1\" on PATH").arg(path));
    }
    const QString shown = shown_path(program);
    if (!QFileInfo(program).isFile()) {
        return std::unexpected(Texts::tr("There is no Blender at %1").arg(shown));
    }
#ifdef Q_OS_WIN
    // Windows would run it in a shell, and ending that leaves the Blender
    // under it running. (On Linux both are ended: process_group.hpp.)
    const QString suffix = QFileInfo(program).suffix().toLower();
    if (suffix == "bat"_L1 || suffix == "cmd"_L1) {
        return std::unexpected(Texts::tr("%1 is a script: choose blender.exe itself").arg(shown));
    }
#endif
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    detail::lead_group(process);
    process.start(program, {u"--version"_s}, QIODevice::ReadOnly);
    if (!process.waitForStarted()) {
        return std::unexpected(
            Texts::tr("%1 could not be started: %2").arg(shown, process.errorString()));
    }
    if (!process.waitForFinished(static_cast<int>(kVersionLimit.count())) &&
        process.state() != QProcess::NotRunning) {
        detail::end_group(process);
        process.waitForFinished();
        return std::unexpected(Texts::tr("%1 did not say its version").arg(shown));
    }
    const std::optional<render::BlenderVersion> version = version_in(process.readAll());
    if (!version) {
        return std::unexpected(
            Texts::tr("%1 is not Blender: it did not say its version").arg(shown));
    }
    if (*version < render::kMinimumBlender) {
        return std::unexpected(Texts::tr("%1 is Blender %2, and rendering needs %3 or newer")
                                   .arg(shown, in_words(*version), oldest()));
    }
    return Blender{.path = program, .version = *version};
}

std::expected<Blender, QString> find_blender(const BlenderPlaces& places) {
    if (!places.setting.isEmpty()) {
        return check_blender(places.setting);
    }
    if (!places.variable.isEmpty()) {
        return check_blender(places.variable);
    }
    QStringList candidates = places.installs;
    if (!places.on_path.isEmpty()) {
        candidates.prepend(places.on_path);
    }
    std::optional<QString> refusal;
    for (const QString& candidate : std::as_const(candidates)) {
        auto blender = check_blender(candidate);
        if (blender) {
            return blender;
        }
        if (!refusal) {
            refusal = std::move(blender.error());
        }
    }
    return std::unexpected(refusal.value_or(
        Texts::tr("Blender was not found: rendering needs Blender %1 or newer").arg(oldest())));
}

}  // namespace lilivy::ui
