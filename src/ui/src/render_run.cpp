// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/render_run.hpp"

#include <QBuffer>
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QImage>
#include <QImageReader>
#include <QLatin1StringView>
#include <QMetaObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <QtTypes>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>

#include "lilivy/render/progress.hpp"
#include "lilivy/render/scene.hpp"
#include "lilivy/ui/blender.hpp"
#include "process_group.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

constexpr auto kScript = "render_scene.py"_L1;

/// A line longer than this is none of ours, and is not kept whole.
constexpr qsizetype kLongestLine = 65'536;

/// The silence allowed for any picture, and for each million of its pixels
/// besides. A batch of samples at a million pixels took 7 to 11 s on the
/// computer ADR028 measured.
constexpr std::chrono::minutes kStallBase{10};
constexpr std::chrono::minutes kStallPerMegapixel{10};
constexpr std::int64_t kMegapixel = 1'000'000;

/// The silence is counted in this many ticks of a timer, rather than read
/// off a clock: a computer that sleeps for an hour ticks once, and its render
/// goes on when it wakes.
constexpr int kStallTicks = 20;

/// How many times, and how far apart, a picture that another program holds is
/// tried once Blender is gone: a second in all, on the UI thread.
constexpr int kOwedTries = 21;
constexpr std::chrono::milliseconds kOwedStep{50};

/// The environment Blender is run in: ours, without the variables that would
/// change a render. BLENDER_OCIO, say, puts another colour configuration in
/// place of Blender's own, one that need not have the view our script asks
/// for.
QProcessEnvironment environment() {
    QProcessEnvironment variables = QProcessEnvironment::systemEnvironment();
    const QStringList names = variables.keys();
    for (const QString& name : names) {
        if (name.startsWith("BLENDER_"_L1, Qt::CaseInsensitive)) {
            variables.remove(name);
        }
    }
    return variables;
}

/// Writes the script into `folder`, where it looks for the scene. Written
/// rather than copied: a copy of a resource is read-only, and Windows does
/// not delete such a file.
bool put_script(const QDir& folder) {
    QFile resource(u":/lilivy/scripts/"_s + kScript);
    QFile file(folder.filePath(kScript));
    if (!resource.open(QIODevice::ReadOnly) || !file.open(QIODevice::WriteOnly)) {
        return false;
    }
    const QByteArray script = resource.readAll();
    return file.write(script) == script.size() && file.flush();
}

/// The file of a shot's picture, `kind` being `shot` for the one in its place
/// and `finished` for the one the script has made and not put there yet.
QString picture_path(const QString& folder, QLatin1StringView kind, std::size_t shot) {
    return QDir(folder).filePath(u"%1%2.png"_s.arg(kind).arg(shot));
}

/// The picture in a PNG file's bytes; null if it is cut short, or of another
/// size than `size`.
QImage decoded(QByteArray& bytes, const render::ImageSize& size) {
    QBuffer buffer(&bytes);
    QImageReader reader(&buffer, "png");
    if (reader.size() != QSize(static_cast<int>(size.width()), static_cast<int>(size.height()))) {
        return {};
    }
    return reader.read();
}

}  // namespace

RenderRun::RenderRun() {
    process_.setProcessChannelMode(QProcess::MergedChannels);
    detail::lead_group(process_);
    connect(&process_, &QProcess::readyReadStandardOutput, this, &RenderRun::read_output);
    connect(&process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        exit_ = Exit{.code = code, .status = status};
        // A slot may keep us from telling for as long as it likes, and
        // Blender has nothing more to say.
        watch_.stop();
        read_output();
    });
    // Queued: on Windows it comes from within `start`, before the caller
    // knows the render began. Any other error ends in `finished` too.
    connect(
        &process_, &QProcess::errorOccurred, this,
        [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                conclude(tr("Blender could not be started: %1").arg(process_.errorString()));
            }
        },
        Qt::QueuedConnection);
    connect(&watch_, &QTimer::timeout, this, [this] {
        read_output();
        ++quiet_ticks_;
        if (quiet_ticks_ >= kStallTicks) {
            give_up(tr("Blender stopped answering, and was ended"));
        }
    });
}

RenderRun::~RenderRun() {
    process_.disconnect(this);
    if (process_.state() != QProcess::NotRunning) {
        detail::end_group(process_);
        process_.waitForFinished();
    }
}

std::chrono::milliseconds RenderRun::stall_limit(std::span<const render::Shot> shots) noexcept {
    const auto pixels_of = [](const render::Shot& shot) {
        return std::int64_t{shot.size.width()} * shot.size.height();
    };
    const std::int64_t pixels =
        shots.empty() ? 0 : std::ranges::max(shots | std::views::transform(pixels_of));
    return kStallBase + (std::chrono::duration_cast<std::chrono::milliseconds>(kStallPerMegapixel) *
                         pixels / kMegapixel);
}

std::expected<void, QString> RenderRun::start(const Blender& blender, const QString& folder,
                                              std::span<const render::Shot> shots) {
    if (busy_) {
        return std::unexpected(tr("A render is running already"));
    }
    if (shots.empty()) {
        return std::unexpected(tr("There is nothing to render"));
    }
    std::vector<ShotState> states;
    std::ranges::transform(shots, std::back_inserter(states),
                           [](const render::Shot& shot) { return ShotState{.size = shot.size}; });
    return launch(blender, folder, std::move(states), {}, stall_limit(shots));
}

std::expected<void, QString> RenderRun::save_blend(const Blender& blender, const QString& folder,
                                                   std::size_t shot) {
    if (busy_) {
        return std::unexpected(tr("A render is running already"));
    }
    // What counts at the end is whether the file is there.
    QFile earlier(QDir(folder).filePath(kBlendFile));
    if (earlier.exists() && !earlier.remove()) {
        return std::unexpected(tr("The render's files cannot be written in %1")
                                   .arg(QDir::toNativeSeparators(QDir(folder).absolutePath())));
    }
    return launch(blender, folder, {}, {u"--"_s, u"--blend"_s, QString::number(shot)},
                  stall_limit({}));
}

std::expected<void, QString> RenderRun::launch(const Blender& blender, const QString& folder,
                                               std::vector<ShotState> shots,
                                               const QStringList& asked,
                                               std::chrono::milliseconds limit) {
    const QDir place(QDir(folder).absolutePath());
    if (!put_script(place)) {
        return std::unexpected(tr("The render's files cannot be written in %1")
                                   .arg(QDir::toNativeSeparators(place.path())));
    }

    busy_ = true;
    folder_ = place.path();
    shots_ = std::move(shots);
    fraction_ = 0.0;
    unread_.clear();
    exit_.reset();
    error_.clear();
    shot_error_.clear();
    quiet_ticks_ = 0;
    ending_ = Ending::None;
    given_up_.clear();

    watch_.start(std::max(own_limit_.value_or(limit) / kStallTicks, std::chrono::milliseconds{1}));
    process_.setProcessEnvironment(environment());
    const QStringList arguments{u"--background"_s,
                                u"--factory-startup"_s,
                                u"--offline-mode"_s,
                                u"--python-exit-code"_s,
                                u"1"_s,
                                u"--python"_s,
                                place.filePath(kScript)};
    process_.start(blender.path, arguments + asked, QIODevice::ReadOnly);
    return {};
}

bool RenderRun::all_made() const {
    return shots_.empty() ? QFileInfo::exists(QDir(folder_).filePath(kBlendFile))
                          : std::ranges::all_of(shots_, &ShotState::done);
}

QString RenderRun::picture_file(const QString& folder, std::size_t shot, bool finished) {
    if (const QString aside = picture_path(folder, "finished"_L1, shot);
        finished && QFileInfo::exists(aside)) {
        return aside;
    }
    return picture_path(folder, "shot"_L1, shot);
}

void RenderRun::stop() {
    if (shots_.empty()) {
        cancel();  // Half a saved scene is nothing to keep.
        return;
    }
    if (busy_ && ending_ == Ending::None) {
        ending_ = Ending::Stopped;
        detail::end_group(process_);
    }
}

void RenderRun::cancel() {
    if (busy_) {
        ending_ = Ending::Cancelled;
        detail::end_group(process_);
    }
}

void RenderRun::give_up(const QString& reason) {
    if (busy_ && ending_ == Ending::None) {
        ending_ = Ending::GivenUp;
        given_up_ = reason;
        detail::end_group(process_);
    }
}

void RenderRun::read_output() {
    const QByteArray printed = process_.readAll();
    if (!printed.isEmpty()) {
        quiet_ticks_ = 0;
        unread_ += printed;
    }
    if (reading_) {
        return;
    }
    reading_ = true;
    tell_late();
    for (qsizetype end = unread_.indexOf('\n'); end >= 0; end = unread_.indexOf('\n')) {
        // Taken out before it is read: a slot it reaches may bring more.
        const QByteArray line = unread_.first(end);
        unread_.remove(0, end + 1);
        read_line(std::string_view(line.constData(), static_cast<std::size_t>(line.size())));
    }
    reading_ = false;
    if (unread_.size() > kLongestLine) {
        unread_.clear();
    }
    if (exit_) {
        // Later, not from here: we may be inside a signal of the process,
        // which goes on with its own end when we return, and would take a
        // render begun by a slot of ours for the one that ended.
        QMetaObject::invokeMethod(this, &RenderRun::settle, Qt::QueuedConnection);
    }
}

void RenderRun::settle() {
    // Reading still, below a slot that handles events: called again after.
    if (!exit_ || reading_) {
        return;
    }
    const Exit gone = *exit_;
    exit_.reset();
    tell_owed();
    conclude(failure_of(gone));
}

void RenderRun::read_line(std::string_view line) {
    if (const std::optional<render::Progress> progress = render::parse_progress(line)) {
        take_progress(*progress);
    } else if (const std::optional<render::ShotFailure> failure =
                   render::parse_shot_failure(line)) {
        // Of one that waits only the place has failed: its picture is whole,
        // and if it is not told of yet it will be.
        if (!tells_nothing() && failure->shot < shots_.size() &&
            !shots_.at(failure->shot).waiting) {
            fail_shot(failure->shot, QString::fromUtf8(failure->reason));
        }
    } else if (const std::optional<std::string_view> reason = render::parse_failure(line)) {
        error_ = QString::fromUtf8(*reason);
    }
}

void RenderRun::take_progress(const render::Progress& progress) {
    // What was printed before a stop still counts; after a cancel nothing
    // does.
    if (tells_nothing() || progress.shot >= shots_.size()) {
        return;
    }
    if (progress.kind == render::ProgressKind::Samples) {
        const double share =
            static_cast<double>(progress.done) / static_cast<double>(progress.samples);
        const double fraction =
            (static_cast<double>(progress.shot) + share) / static_cast<double>(shots_.size());
        if (fraction > fraction_) {
            fraction_ = fraction;
            Q_EMIT this->progressed(fraction);
        }
        return;
    }
    ShotState& shot = shots_.at(progress.shot);
    if (shot.done || shot.failed) {
        return;
    }
    // One that waits is whole, and is read where it is: its place may not be
    // free until every shot is made, if ever.
    shot.waiting = progress.kind == render::ProgressKind::Waiting;
    shot.owed = true;
    shot.whole = progress.done == progress.samples;
    tell_picture(progress.shot);
}

void RenderRun::tell_late() {
    for (std::size_t index = 0; index < shots_.size() && !tells_nothing(); ++index) {
        if (shots_.at(index).owed && shots_.at(index).whole) {
            tell_picture(index);
        }
    }
}

void RenderRun::tell_picture(std::size_t index) {
    // Read whole and closed before it is decoded: on Windows the script
    // cannot put the next picture in the place of a file that is open.
    QFile file(picture_file(folder_, index, shots_.at(index).waiting));
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    QByteArray bytes = file.readAll();
    file.close();
    ShotState& shot = shots_.at(index);
    shot.owed = false;
    const QImage picture = decoded(bytes, shot.size);
    if (picture.isNull()) {
        // A preview may be missed; the next one comes. A finished picture
        // that is none is a shot that failed, on a full disk say.
        if (shot.whole) {
            fail_shot(index, tr("The picture Blender made cannot be read"));
        }
        return;
    }
    shot.pictured = true;
    if (shot.whole) {
        shot.done = true;
        Q_EMIT this->shot_done(index, picture);
    } else {
        Q_EMIT this->preview(index, picture);
    }
}

void RenderRun::fail_shot(std::size_t index, const QString& reason) {
    ShotState& shot = shots_.at(index);
    if (shot.done || shot.failed) {
        return;
    }
    shot.failed = true;
    shot.owed = false;
    if (shot_error_.isEmpty()) {
        shot_error_ = reason;
    }
    Q_EMIT this->shot_failed(index, reason);
}

void RenderRun::tell_owed() {
    for (int tries = 0;
         tries < kOwedTries && !tells_nothing() && std::ranges::any_of(shots_, &ShotState::owed);
         ++tries) {
        if (tries > 0) {
            QThread::sleep(kOwedStep);
        }
        for (std::size_t index = 0; index < shots_.size(); ++index) {
            if (shots_.at(index).owed && !tells_nothing()) {
                tell_picture(index);
            }
        }
    }
    for (std::size_t index = 0; index < shots_.size() && !tells_nothing(); ++index) {
        if (shots_.at(index).owed && shots_.at(index).whole) {
            fail_shot(index, tr("The picture Blender made cannot be read"));
        }
    }
}

std::optional<QString> RenderRun::failure_of(const Exit& gone) const {
    // With everything made it is a good render, however Blender quit.
    if (all_made()) {
        return std::nullopt;
    }
    if (gone.status == QProcess::CrashExit) {
        return tr("Blender ended unexpectedly");
    }
    if (gone.code != 0) {
        return error_.isEmpty() ? tr("Blender ended with exit code %1").arg(gone.code)
                                : tr("Blender could not render: %1").arg(error_);
    }
    if (!shot_error_.isEmpty()) {
        return shot_error_;
    }
    if (std::ranges::any_of(shots_, &ShotState::owed)) {
        return tr("The picture Blender made cannot be read");
    }
    return shots_.empty() ? tr("Blender ended without saving the scene")
                          : tr("Blender ended before every picture was made");
}

void RenderRun::conclude(const std::optional<QString>& failure) {
    std::optional<QString> reason = failure;
    switch (ending_) {
        case Ending::None:
            break;
        case Ending::Stopped:
            // However the process ended: what counts is what it left.
            if (std::ranges::any_of(shots_, &ShotState::pictured)) {
                reason.reset();
            } else {
                reason = tr("Stopped before there was a picture");
            }
            break;
        case Ending::Cancelled:
            reason = tr("Cancelled");
            break;
        case Ending::GivenUp:
            // Everything may be there, and Blender stuck on its way out.
            if (all_made()) {
                reason.reset();
            } else {
                reason = given_up_;
            }
            break;
    }
    watch_.stop();
    busy_ = false;
    if (reason) {
        Q_EMIT this->failed(*reason);
    } else {
        Q_EMIT this->finished();
    }
}

}  // namespace lilivy::ui
