// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/render_studio.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPointer>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QtTypes>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <utility>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/render_mesh.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/render/scene.hpp"
#include "lilivy/ui/blender.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/file_path.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/language.hpp"
#include "lilivy/ui/placement.hpp"
#include "lilivy/ui/render_batch.hpp"
#include "lilivy/ui/render_order.hpp"
#include "lilivy/ui/render_run.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "staged_file.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

constexpr geometry::GeometryErrorKind kCancelled = geometry::GeometryErrorKind::Cancelled;

/// What the files of a design with no name of its own begin with.
constexpr auto kUnnamed = "design"_L1;

/// How many files a line for the user names, of those a batch did not write.
constexpr qsizetype kNamed = 3;

/// The file of the picture of the shot at `index`, in its scene's folder.
QString picture_name(std::size_t index) { return u"shot%1.png"_s.arg(index); }

/// `path` as a person reads it.
QString shown(const QString& path) { return QDir::toNativeSeparators(path); }

bool has_suffix(const QString& path, QStringView suffix) {
    return QFileInfo(path).suffix().compare(suffix, Qt::CaseInsensitive) == 0;
}

/// Copies `source` over `path`, so that the file there is replaced whole or
/// stays: why not, in words for the user, if it could not.
std::optional<QString> copy_over(const QString& source, const QString& path) {
    const QString file = QFileInfo(path).fileName();
    const std::unique_ptr<QTemporaryDir> staging = detail::staging_beside(path);
    if (staging == nullptr || !QFile::copy(source, staging->filePath(file))) {
        return RenderStudio::tr("%1: the file cannot be written").arg(file);
    }
    return detail::move_over(staging->filePath(file), path);
}

/// Why the picture of a render cannot go to `file`, if it cannot.
std::optional<QString> no_picture_file(const QString& file) {
    const QFileInfo about(file);
    if (!has_suffix(file, u"png")) {
        return RenderStudio::tr("%1: a picture is a .png file").arg(about.fileName());
    }
    if (!about.absoluteDir().exists()) {
        return RenderStudio::tr("There is no folder %1").arg(shown(about.absolutePath()));
    }
    if (about.exists()) {
        return RenderStudio::tr("%1 is there already: give another name")
            .arg(shown(about.absoluteFilePath()));
    }
    return std::nullopt;
}

/// Why the pictures of a batch cannot go to its folder, if they cannot.
std::optional<QString> no_room_for(const BatchOrder& order,
                                   std::span<const BatchPicture> pictures) {
    const QString& folder = order.settings.folder;
    if (folder.isEmpty()) {
        return RenderStudio::tr("Choose the folder for the pictures first");
    }
    if (!QFileInfo(folder).isDir()) {
        return RenderStudio::tr("There is no folder %1").arg(shown(folder));
    }
    if (const QStringList there = files_there(pictures, folder);
        !there.isEmpty() && !order.replace) {
        return RenderStudio::tr(
                   "%1 already has %2 of the files, %3 the first: choose another "
                   "folder, or type replace to write over them")
            .arg(shown(folder), QString::number(there.size()), there.constFirst());
    }
    if (detail::staging_beside(QDir(folder).filePath(pictures.front().file)) == nullptr) {
        return RenderStudio::tr("No file can be written in %1").arg(shown(folder));
    }
    return std::nullopt;
}

/// As `no_picture_file`, and whether its folder takes a file: tried before the
/// render, and not when the picture is made, hours from there.
std::optional<QString> no_room_for(const QString& file) {
    if (auto refusal = no_picture_file(file)) {
        return refusal;
    }
    if (detail::staging_beside(file) == nullptr) {
        return RenderStudio::tr("No file can be written in %1")
            .arg(shown(QFileInfo(file).absolutePath()));
    }
    return std::nullopt;
}

/// Copies of the shapes `order` names, in its order, made on the UI thread so
/// that the job shares no kernel object with the document (ADR024); or why
/// one cannot be made, in words for the user.
std::expected<std::vector<JobInput>, QString> copies(const geometry::Document& document,
                                                     const RenderOrder& order) {
    std::vector<JobInput> inputs;
    inputs.reserve(order.parts.size());
    for (const RenderPart& part : order.parts) {
        const auto object = document.model().object(part.id);
        if (!object) {
            return std::unexpected(
                RenderStudio::tr("That object no longer exists."));  // `render_order` found it.
        }
        auto shape = geometry::isolated(object->get().shape);
        if (!shape) {
            return std::unexpected(translated(shape.error().message));
        }
        inputs.push_back({.id = part.id, .shape = *std::move(shape), .mesh = {}});
    }
    return inputs;
}

/// The shots of `pictures` in `viewports`, of what `order` shows of
/// `document`: each with its view's camera, carried round the middle of what
/// is shown.
std::vector<render::Shot> shots_of(std::span<const BatchPicture> pictures,
                                   const render::ImageSize& size, const ViewportGrid& viewports,
                                   const geometry::Document& document, const RenderOrder& order) {
    std::vector<geometry::ObjectId> ids;
    std::ranges::transform(order.parts, std::back_inserter(ids), &RenderPart::id);
    const auto box = bounds_of(document.model(), ids);
    const core::Point3 middle = box ? centre_of(*box) : core::Point3{.x = 0, .y = 0, .z = 0};
    const core::Vec3 axis{.x = static_cast<float>(middle.x),
                          .y = static_cast<float>(middle.y),
                          .z = static_cast<float>(middle.z)};
    std::vector<render::Shot> shots;
    shots.reserve(pictures.size());
    for (const BatchPicture& picture : pictures) {
        core::Camera camera = viewports.viewport(picture.view).camera_shown();
        camera.turn_about(axis, picture.turn);
        shots.push_back({.camera = camera, .size = size, .metal = picture.metal});
    }
    return shots;
}

/// The scene of `order` seen from `shots`, its objects' shapes being `inputs`
/// in the same order, meshed one after the other: what the job makes.
std::expected<render::RenderScene, geometry::GeometryError> meshed(
    const RenderOrder& order, std::span<const JobInput> inputs,
    const std::vector<render::Shot>& shots, const render::Look& look,
    const geometry::Interrupt& interrupt) {
    std::vector<render::RenderObject> objects;
    objects.reserve(inputs.size());
    for (std::size_t index = 0; index < inputs.size(); ++index) {
        interrupt.stage(index, inputs.size());
        auto mesh =
            geometry::render_mesh(inputs[index].shape, geometry::RenderMeshOptions{}, interrupt);
        if (!mesh) {
            return std::unexpected(std::move(mesh).error());
        }
        const RenderPart& part = order.parts.at(index);
        if (part.faceted) {
            mesh->normals.clear();
        }
        objects.push_back({.mesh = *std::move(mesh), .surface = part.surface});
    }
    auto scene = render::RenderScene::make(std::move(objects), shots, look);
    if (!scene) {
        return std::unexpected(
            geometry::GeometryError{.kind = geometry::GeometryErrorKind::InvalidArgument,
                                    .message = core::Message::verbatim(scene.error().message)});
    }
    return *std::move(scene);
}

/// Writes `scene` in `folder`, for as long as `interrupt` is not stopped.
std::expected<void, geometry::GeometryError> written(const QTemporaryDir& folder,
                                                     const render::RenderScene& scene,
                                                     const geometry::Interrupt& interrupt) {
    if (!folder.isValid()) {
        return std::unexpected(geometry::GeometryError{
            .kind = geometry::GeometryErrorKind::KernelFailure,
            .message = core::Message{core::marked("Message", "no folder can be made for it: %1"),
                                     folder.errorString().toStdString()}});
    }
    if (interrupt.stopped()) {
        return std::unexpected(geometry::GeometryError{
            .kind = kCancelled, .message = core::phrase("Message", "the render was cancelled")});
    }
    // A second at most, so it is not stopped halfway.
    if (auto files = render::write_scene(to_path(folder.path()), scene, std::stop_token{});
        !files) {
        return std::unexpected(
            geometry::GeometryError{.kind = geometry::GeometryErrorKind::KernelFailure,
                                    .message = core::Message::verbatim(files.error().message)});
    }
    return {};
}

}  // namespace

RenderStudio::RenderStudio(DocumentController& document, ViewportGrid& viewports)
    : document_{&document}, viewports_{&viewports}, design_{kUnnamed} {
    // A job that ends without landing, cancelled as a rule: the runner says
    // why, and the studio is free again.
    connect(&document_->jobs(), &GeometryJobs::failed, this, [this] {
        if (phase_ == Phase::Checking || phase_ == Phase::Preparing) {
            enter(Phase::Idle);
        }
    });
    connect(&run_, &RenderRun::progressed, this, &RenderStudio::progressed);
    connect(&run_, &RenderRun::preview, this, [this](std::size_t shot, const QImage& picture) {
        latest_ = Taken{.shot = shot, .picture = picture};
        Q_EMIT this->previewed(picture);
    });
    connect(&run_, &RenderRun::shot_done, this, &RenderStudio::take_finished);
    connect(&run_, &RenderRun::shot_failed, this, &RenderStudio::lose_picture);
    connect(&run_, &RenderRun::finished, this, [this] { end(std::nullopt); });
    connect(&run_, &RenderRun::failed, this, [this](const QString& reason) { end(reason); });
}

RenderStudio::~RenderStudio() {
    if (batch_ && next_) {
        write_again(*batch_, next_->folder->path());
    }
}

void RenderStudio::enter(Phase phase) {
    phase_ = phase;
    if (phase == Phase::Idle) {
        batch_.reset();  // However it ended, before Blender or after.
    }
    Q_EMIT this->phase_changed();
}

bool RenderStudio::refuses_a_job() {
    if (document_->busy()) {
        Q_EMIT this->told(busy_refusal(document_->jobs().title()));
        return true;
    }
    return refuses();
}

bool RenderStudio::refuses() {
    if (phase_ != Phase::Idle) {
        Q_EMIT this->told(phase_ == Phase::Saving
                              ? tr("Blender is saving a scene: wait for it, or stop it")
                              : tr("A render is running already: wait for it, or stop it"));
        return true;
    }
    return false;
}

bool RenderStudio::render(const StudioSettings& settings, const QString& file) {
    if (refuses_a_job()) {
        return false;
    }
    if (const auto refusal = file.isEmpty() ? std::nullopt : no_room_for(file)) {
        Q_EMIT this->told(*refusal);
        return false;
    }
    const BatchPicture alone{.file = {}, .view = settings.view, .metal = std::nullopt};
    const std::optional<QString> summary = start_job(settings, std::span(&alone, 1));
    if (!summary) {
        return false;
    }
    file_ = file.isEmpty() ? QString() : QFileInfo(file).absoluteFilePath();
    Q_EMIT this->told(tr("Rendering %1").arg(*summary));
    enter(Phase::Preparing);
    return true;
}

bool RenderStudio::render_batch(const StudioSettings& settings, const BatchOrder& order) {
    if (refuses_a_job()) {
        return false;
    }
    std::vector<BatchPicture> pictures =
        batch_pictures(order.kind, order.settings, settings.view, design_);
    if (pictures.empty()) {
        Q_EMIT this->told(tr("Nothing to render: choose a view and a metal"));
        return false;
    }
    if (const auto refusal = no_room_for(order, pictures)) {
        Q_EMIT this->told(*refusal);
        return false;
    }
    const std::optional<QString> summary = start_job(settings, pictures);
    if (!summary) {
        return false;
    }
    // Whole, so that it is the same folder wherever the program goes.
    const QString folder = QDir(order.settings.folder).absolutePath();
    const std::size_t total = pictures.size();
    QStringList replaced = order.replace ? files_there(pictures, folder) : QStringList();
    batch_ = Batch{.pictures = std::move(pictures),
                   .folder = folder,
                   .replaced = std::move(replaced),
                   .lost = {},
                   .again = {}};
    Q_EMIT this->told(tr("Rendering %1; %2 pictures into %3")
                          .arg(*summary, QString::number(total), shown(folder)));
    enter(Phase::Preparing);
    return true;
}

std::optional<QString> RenderStudio::start_job(const StudioSettings& settings,
                                               std::span<const BatchPicture> pictures) {
    const geometry::Document& document = document_->document();
    auto order = render_order(document, settings);
    if (!order) {
        Q_EMIT this->told(order.error());
        return std::nullopt;
    }
    auto inputs = copies(document, *order);
    if (!inputs) {
        Q_EMIT this->told(inputs.error());
        return std::nullopt;
    }
    std::vector<render::Shot> shots =
        shots_of(pictures, settings.size, *viewports_, document, *order);
    QString summary = render_summary(*order);
    const QPointer<RenderStudio> studio{this};
    const bool started = document_->jobs().start(
        tr("Render"), *std::move(inputs),
        [studio, known = blender_, order = *std::move(order), shots = std::move(shots),
         look = settings.look](std::span<const JobInput> given,
                               const geometry::Interrupt& interrupt) {
            return prepare(studio, known, order, given, shots, look, interrupt);
        });
    if (!started) {
        return std::nullopt;  // `refuses_a_job` has found the runner free.
    }
    return summary;
}

std::expected<Landing, geometry::GeometryError> RenderStudio::prepare(
    const QPointer<RenderStudio>& studio, const std::optional<Blender>& known,
    const RenderOrder& order, std::span<const JobInput> inputs,
    const std::vector<render::Shot>& shots, const render::Look& look,
    const geometry::Interrupt& interrupt) {
    // First, so that nobody waits for a mesh nothing can render.
    auto found = known ? std::expected<Blender, QString>{*known} : find_blender();
    if (!found) {
        return Landing{[studio, reason = std::move(found).error()] {
            if (studio) {
                studio->enter(Phase::Idle);
                Q_EMIT studio->blender_missing(reason);
            }
        }};
    }
    const auto made = meshed(order, inputs, shots, look, interrupt);
    if (!made) {
        return unprepared(studio, made.error());
    }
    auto folder = std::make_unique<QTemporaryDir>(QDir::tempPath() + u"/lilivy-render-XXXXXX"_s);
    if (const auto ready = written(*folder, *made, interrupt); !ready) {
        return unprepared(studio, ready.error());
    }
    return Landing{[studio, scene = Scene{.blender = *std::move(found),
                                          .folder = std::move(folder),
                                          .shots = shots,
                                          .shown = 0,
                                          .picture = {}}]() mutable {
        if (studio) {
            studio->begin(std::move(scene));
        }
    }};
}

std::expected<Landing, geometry::GeometryError> RenderStudio::unprepared(
    const QPointer<RenderStudio>& studio, const geometry::GeometryError& error) {
    if (error.kind == kCancelled) {
        return std::unexpected(error);
    }
    return Landing{[studio, reason = translated(error.message)] {
        if (studio) {
            studio->enter(Phase::Idle);
            Q_EMIT studio->told(tr("Not rendered: %1").arg(reason));
        }
    }};
}

void RenderStudio::begin(Scene scene) {
    blender_ = scene.blender;
    next_ = std::move(scene);
    latest_.reset();
    finished_.reset();
    stopped_ = false;
    if (const auto started = run_.start(next_->blender, next_->folder->path(), next_->shots);
        !started) {
        next_.reset();
        enter(Phase::Idle);
        Q_EMIT this->told(tr("Not rendered: %1").arg(started.error()));
        return;
    }
    enter(Phase::Rendering);
}

void RenderStudio::stop() {
    switch (phase_) {
        case Phase::Idle:
            break;
        case Phase::Checking:
        case Phase::Preparing:
            document_->jobs().cancel();
            break;
        case Phase::Rendering:
        case Phase::Saving:
            stopped_ = true;
            run_.stop();
            break;
    }
}

void RenderStudio::end(const std::optional<QString>& reason) {
    if (phase_ == Phase::Saving) {
        end_saving(reason);
    } else {
        end_render(reason);
    }
}

void RenderStudio::take_finished(std::size_t index, const QImage& picture) {
    Taken taken{.shot = index, .picture = picture, .whole = true};
    if (batch_ && next_) {
        const QTemporaryDir& made = *next_->folder;
        taken.written = write_picture(*batch_, index, made.path());
        // One picture is kept, for Save As: hundreds of them, written where
        // they were wanted, would fill the disk twice.
        if (finished_ && finished_->written) {
            QFile::remove(made.filePath(picture_name(finished_->shot)));
        }
    }
    finished_ = taken;
    latest_ = std::move(taken);
    Q_EMIT this->previewed(picture);
    if (batch_) {
        Q_EMIT this->batch_went_on(batch_->written + static_cast<std::size_t>(batch_->lost.size()),
                                   batch_->pictures.size());
    }
}

bool RenderStudio::write_picture(Batch& batch, std::size_t index, const QString& folder) {
    const QString& file = batch.pictures.at(index).file;
    const QString path = QDir(batch.folder).filePath(file);
    // Hours may have passed: what has come to have the name is not ours.
    if (QFileInfo::exists(path) && !batch.replaced.contains(file)) {
        batch.lost << file;
        Q_EMIT this->told(
            tr("Not written: %1: a file has come to have the name, and is kept").arg(file));
        return false;
    }
    if (const auto failure = copy_over(RenderRun::picture_file(folder, index, true), path)) {
        batch.lost << file;
        batch.again.push_back(index);
        Q_EMIT this->told(tr("Not written yet, and tried again at the end: %1").arg(*failure));
        return false;
    }
    ++batch.written;
    return true;
}

void RenderStudio::write_again(Batch& batch, const QString& folder) {
    if (!QDir(batch.folder).exists()) {
        return;  // Away still, which hundreds of tries would take long to say.
    }
    for (const std::size_t index : batch.again) {
        const QString& file = batch.pictures.at(index).file;
        const QString path = QDir(batch.folder).filePath(file);
        const bool ours = !QFileInfo::exists(path) || batch.replaced.contains(file);
        if (ours && !copy_over(RenderRun::picture_file(folder, index, true), path)) {
            batch.lost.removeOne(file);
            ++batch.written;
        }
    }
}

void RenderStudio::clear_written(const Batch& batch, const QString& folder, std::size_t shown) {
    for (std::size_t index = 0; index < batch.pictures.size(); ++index) {
        if (index != shown && !batch.lost.contains(batch.pictures.at(index).file)) {
            QFile::remove(RenderRun::picture_file(folder, index, true));
        }
    }
}

void RenderStudio::lose_picture(std::size_t index, const QString& reason) {
    if (!batch_) {
        return;  // The end of the render says it.
    }
    const QString& file = batch_->pictures.at(index).file;
    batch_->lost << file;
    Q_EMIT this->told(tr("%1 is not made: %2").arg(file, reason));
    Q_EMIT this->batch_went_on(batch_->written + static_cast<std::size_t>(batch_->lost.size()),
                               batch_->pictures.size());
}

void RenderStudio::end_render(const std::optional<QString>& reason) {
    const QString file = std::exchange(file_, {});
    std::optional<Scene> scene = std::exchange(next_, std::nullopt);
    std::optional<Batch> batch = std::exchange(batch_, std::nullopt);
    if (batch && scene) {
        write_again(*batch, scene->folder->path());
    }
    const bool whole = finished_.has_value();
    // Of a render that fails only a picture it had finished is kept, a
    // batch's: with none its scene goes, and the picture before it stays.
    std::optional<Taken> taken = std::exchange(reason ? finished_ : latest_, std::nullopt);
    latest_.reset();
    finished_.reset();
    if (reason) {
        // One that is no longer there would fail every render: it is looked
        // for again.
        blender_.reset();
    }
    if (scene && taken) {
        scene->shown = taken->shot;
        scene->picture = RenderRun::picture_file(scene->folder->path(), taken->shot, taken->whole);
        if (batch) {
            clear_written(*batch, scene->folder->path(), taken->shot);
        }
        kept_ = std::move(scene);
        picture_ = std::move(taken->picture);
    }
    enter(Phase::Idle);
    if (batch) {
        tell_batch(*batch, reason);
        return;
    }
    if (reason) {
        Q_EMIT this->told(stopped_ ? *reason : tr("Not rendered: %1").arg(*reason));
        return;
    }
    if (!whole) {
        // What was typed asked for the finished picture.
        Q_EMIT this->told(file.isEmpty()
                              ? tr("Stopped: the picture so far is kept")
                              : tr("Stopped: the picture so far is kept, and %1 not written")
                                    .arg(QFileInfo(file).fileName()));
        return;
    }
    if (file.isEmpty()) {
        Q_EMIT this->told(tr("Rendered"));
        return;
    }
    // Hours may have passed: what has come to have the name is not ours.
    if (const auto refusal = no_picture_file(file)) {
        Q_EMIT this->told(tr("Rendered, and not saved: %1").arg(*refusal));
        return;
    }
    save_as(file);
}

void RenderStudio::tell_batch(const Batch& batch, const std::optional<QString>& reason) {
    const std::size_t total = batch.pictures.size();
    if (batch.written == total) {
        Q_EMIT this->told(
            tr("Rendered: %1 pictures are in %2").arg(QString::number(total), shown(batch.folder)));
        return;
    }
    const QString made =
        tr("%1 of %2 pictures are in %3")
            .arg(QString::number(batch.written), QString::number(total), shown(batch.folder));
    const auto lost = static_cast<std::size_t>(batch.lost.size());
    if (stopped_) {
        Q_EMIT this->told(tr("Stopped: %1").arg(made));
    } else if (reason && batch.written + lost < total) {
        // Blender itself went, and the pictures left with it.
        Q_EMIT this->told(tr("%1: %2").arg(*reason, made));
    } else {
        const QString names = batch.lost.first(std::min(batch.lost.size(), kNamed)).join(u", "_s);
        Q_EMIT this->told(batch.lost.size() > kNamed
                              ? tr("%1; not %2 and %3 more")
                                    .arg(made, names, QString::number(batch.lost.size() - kNamed))
                              : tr("%1; not %2").arg(made, names));
    }
}

void RenderStudio::name_design(const QString& name) {
    const QString shown = name.isEmpty() ? kUnnamed.toString() : name;
    if (shown != design_) {
        design_ = shown;
        Q_EMIT this->design_named();
    }
}

bool RenderStudio::save_as(const QString& path) {
    if (refuses()) {
        return false;
    }
    if (!kept_) {
        Q_EMIT this->told(tr("There is no picture to save yet"));
        return false;
    }
    if (has_suffix(path, u"blend")) {
        if (const auto started = run_.save_blend(blender_.value_or(kept_->blender),
                                                 kept_->folder->path(), kept_->shown);
            !started) {
            Q_EMIT this->told(started.error());
            return false;
        }
        file_ = path;
        stopped_ = false;
        enter(Phase::Saving);
        return true;
    }
    if (!has_suffix(path, u"png")) {
        Q_EMIT this->told(tr("%1: a picture is saved as .png, and its scene as .blend")
                              .arg(QFileInfo(path).fileName()));
        return false;
    }
    if (const auto failure = copy_over(kept_->picture, path)) {
        Q_EMIT this->told(*failure);
        return false;
    }
    Q_EMIT this->told(tr("Saved %1").arg(shown(path)));
    return true;
}

void RenderStudio::end_saving(const std::optional<QString>& reason) {
    const QString path = std::exchange(file_, {});
    enter(Phase::Idle);
    std::optional<QString> failure = reason;
    if (!failure && kept_) {
        failure = copy_over(kept_->folder->filePath(RenderRun::kBlendFile), path);
    }
    if (failure) {
        Q_EMIT this->told(tr("%1 is not saved: %2").arg(QFileInfo(path).fileName(), *failure));
        return;
    }
    Q_EMIT this->told(tr("Saved %1").arg(shown(path)));
}

bool RenderStudio::find() { return check(std::nullopt); }

bool RenderStudio::locate(const QString& path) { return check(path); }

bool RenderStudio::check(const std::optional<QString>& path) {
    if (refuses_a_job()) {
        return false;
    }
    const QPointer<RenderStudio> studio{this};
    const bool started = document_->jobs().start(
        tr("Looking for Blender"), {},
        [studio, path](std::span<const JobInput> /*inputs*/, const geometry::Interrupt& /*unused*/)
            -> std::expected<Landing, geometry::GeometryError> {
            auto found = path ? check_blender(*path) : find_blender();
            return Landing{[studio, path, found = std::move(found)] {
                if (!studio) {
                    return;
                }
                if (found && path) {
                    QSettings{}.setValue(kBlenderSetting, found->path);
                }
                if (found) {
                    studio->blender_ = *found;
                } else if (!path) {
                    studio->blender_.reset();
                }
                studio->enter(Phase::Idle);
                if (found) {
                    Q_EMIT studio->told(tr("Blender %1.%2.%3 at %4")
                                            .arg(found->version.major)
                                            .arg(found->version.minor)
                                            .arg(found->version.patch)
                                            .arg(shown(found->path)));
                } else if (path) {
                    Q_EMIT studio->told(found.error());
                } else {
                    Q_EMIT studio->blender_missing(found.error());
                }
            }};
        });
    if (started) {
        enter(Phase::Checking);
    }
    return started;
}

}  // namespace lilivy::ui
