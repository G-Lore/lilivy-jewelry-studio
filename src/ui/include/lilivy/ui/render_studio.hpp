// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/render/scene.hpp"
#include "lilivy/ui/blender.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/render_batch.hpp"
#include "lilivy/ui/render_order.hpp"
#include "lilivy/ui/render_run.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "lilivy/ui/viewport_grid.hpp"

namespace lilivy::ui {

/// Renders the open document with Blender (ADR028), a picture or a batch of
/// them at a time, and keeps the last picture made until the next is.
///
/// A render has two parts. First a job on the document's worker ("Render",
/// ADR024) finds Blender, meshes a copy of every object
/// (`geometry::render_mesh`) and writes the scene: for those seconds the
/// document is busy. Then Blender renders what was written, in a process of
/// its own, for as long as it takes, and the document is free: an edit made
/// meanwhile does not reach the picture. A batch is one scene with many
/// shots, so its design is meshed and Blender started once.
///
/// Everything it has to say goes out as signals: it shows nothing itself.
class RenderStudio final : public QObject {
    Q_OBJECT

public:
    /// What the studio is doing.
    enum class Phase : std::uint8_t {
        Idle,
        Checking,   ///< A job asks a Blender for its version.
        Preparing,  ///< A job meshes the design and writes the scene.
        Rendering,  ///< Blender renders. The document is free.
        Saving,     ///< Blender writes the scene as a `.blend` file.
    };

    /// `document` and `viewports` must outlive the studio.
    RenderStudio(DocumentController& document, ViewportGrid& viewports);
    RenderStudio(const RenderStudio&) = delete;
    RenderStudio& operator=(const RenderStudio&) = delete;
    RenderStudio(RenderStudio&&) = delete;
    RenderStudio& operator=(RenderStudio&&) = delete;
    /// Ends what goes on. The finished pictures of a batch that are not in
    /// their folder yet are tried once more.
    ~RenderStudio() override;

    /// Starts a render of the document as it is now (`render_order`), seen as
    /// `settings.view` shows it. With `file`, a `.png` name, the finished
    /// picture is written there too. Returns whether the job started; if not,
    /// `told` has said why: the studio or the document is busy, there is
    /// nothing to render, or `file` cannot be a picture's: its folder is
    /// missing or takes no file, or a file has the name already, which is
    /// never written over without asking.
    bool render(const StudioSettings& settings, const QString& file = {});

    /// Starts a batch (`batch_pictures`) of the document as it is now, each
    /// picture as `settings` says but for its view and metal, and writes each
    /// to its folder as soon as it is finished. A metal takes the place of
    /// every metal in the picture, and of no stone; the design stays as it
    /// is. A turntable goes round the vertical line through the middle of the
    /// design. A picture that fails, or cannot be written, is told of, and the
    /// rest go on. Returns whether the job started; if not, `told` has said
    /// why: as for `render`, or there is no picture in the batch, its folder
    /// is missing or takes no file, or has files of those names and
    /// `order.replace` is not set. One that comes to be there later is kept.
    bool render_batch(const StudioSettings& settings, const BatchOrder& order);

    /// Ends what the studio is doing. A render keeps the picture made so far,
    /// if there is one, and a batch the files written; anything else keeps
    /// nothing.
    void stop();

    /// What the names of a batch's files begin with, from now on: the name of
    /// the design's file, without its suffix; or `design`, if it is empty.
    void name_design(const QString& name);
    [[nodiscard]] const QString& design() const noexcept { return design_; }

    /// Writes the last picture to `path`, a `.png` name; or, for a `.blend`
    /// name, starts Blender (`blender`, or without it the one that rendered) to
    /// save the scene it was rendered from, to go on with by hand. The document may be busy. The
    /// file that has the name is replaced, in one step, and kept if anything fails. Returns whether
    /// it was written, or started; `told` says how it went.
    bool save_as(const QString& path);

    /// Looks for a Blender (`find_blender`), in a job, and `told` says which
    /// one renders, or `blender_missing` why none does. Returns whether the
    /// job started; if not, `told` has said why.
    bool find();

    /// As `find`, for the Blender at `path`: a good one is what renders from
    /// now on (`kBlenderSetting`); of any other `told` says what is wrong with
    /// it, and nothing changes.
    bool locate(const QString& path);

    /// Whether the document is busy, or else the studio; `told` says with what.
    /// What is about to ask how a render is to go asks this first.
    bool refuses_a_job();

    [[nodiscard]] Phase phase() const noexcept { return phase_; }

    /// Whether what is being prepared or rendered is a batch.
    [[nodiscard]] bool in_batch() const noexcept { return batch_.has_value(); }

    /// The last picture made; null before there is one. A render that fails
    /// leaves the one before it, and a batch the last it finished.
    [[nodiscard]] const QImage& picture() const noexcept { return picture_; }

    /// The Blender that renders, once one has been looked for and found.
    [[nodiscard]] const std::optional<Blender>& blender() const noexcept { return blender_; }

Q_SIGNALS:
    /// `phase` changed, and with `Idle` what the last one was for is done:
    /// `picture` is what there is to show.
    void phase_changed();

    /// How far the render has gone, from 0 to 1.
    void progressed(double fraction);

    /// The picture so far of the render going on.
    void previewed(const QImage& picture);

    /// Of the pictures of the batch going on, `ended` are written or have
    /// failed, of `total`.
    void batch_went_on(std::size_t ended, std::size_t total);

    /// `design` changed.
    void design_named();

    /// Something for the user to read: what a render shows, how it ended, why
    /// one does not start.
    void told(const QString& message);

    /// No Blender new enough was found, for `reason`.
    void blender_missing(const QString& reason);

private:
    /// A scene written for Blender, and the one that renders it. Its folder
    /// goes with it.
    struct Scene {
        Blender blender;
        std::unique_ptr<QTemporaryDir> folder;
        std::vector<render::Shot> shots;
        std::size_t shown;  ///< The shot whose picture is `picture_`, once one is.
        QString picture;    ///< The file of that picture.
    };

    /// A picture of a shot, and whether its batch has written its file.
    struct Taken {
        std::size_t shot;
        QImage picture;
        bool whole = false;  ///< It is the finished one.
        bool written = false;
    };

    /// The batch going on, and how its pictures have fared.
    struct Batch {
        std::vector<BatchPicture> pictures;
        QString folder;
        QStringList replaced;  ///< The files there at the start, to be written over.
        std::size_t written = 0;
        QStringList lost;                ///< The files not made, or not written.
        std::vector<std::size_t> again;  ///< Of the lost, those to be tried again at the end.
    };

    void enter(Phase phase);
    /// What the job of a render does, on the worker: finds Blender, unless
    /// `known` is it, then meshes `inputs`, the shapes of `order`, and writes
    /// the scene. What it lands is for `studio`, if it is still there.
    static std::expected<Landing, geometry::GeometryError> prepare(
        const QPointer<RenderStudio>& studio, const std::optional<Blender>& known,
        const RenderOrder& order, std::span<const JobInput> inputs,
        const std::vector<render::Shot>& shots, const render::Look& look,
        const geometry::Interrupt& interrupt);
    /// The end of a job that made no scene for `error`: a cancel is the
    /// runner's to tell, anything else the studio's.
    static std::expected<Landing, geometry::GeometryError> unprepared(
        const QPointer<RenderStudio>& studio, const geometry::GeometryError& error);
    /// Starts the job of a render of `pictures`: what it shows, for a person
    /// (`render_summary`), or none if it did not start, and `told` has said
    /// why.
    std::optional<QString> start_job(const StudioSettings& settings,
                                     std::span<const BatchPicture> pictures);
    /// Whether the studio is busy; `told` says with what.
    bool refuses();
    /// Starts the job that asks for `path`, or with none looks for a Blender.
    bool check(const std::optional<QString>& path);
    /// The end of the job of a render: starts Blender on the scene.
    void begin(Scene scene);
    /// The end of what Blender was doing, well or, with a `reason`, not.
    void end(const std::optional<QString>& reason);
    void end_render(const std::optional<QString>& reason);
    /// Writes the finished picture of the shot at `index`, in the scene's
    /// `folder`, where `batch` wants it: whether it could, `told` saying why
    /// not. One that only the file system kept from it is for
    /// `write_again`.
    bool write_picture(Batch& batch, std::size_t index, const QString& folder);
    /// Tries once more, at the end of `batch`, to write what could not be: a
    /// file may be closed by then, or a disk back.
    static void write_again(Batch& batch, const QString& folder);
    /// Leaves in the scene's `folder`, of the pictures `batch` has written,
    /// that of the shot at `shown` alone: those that waited for their place
    /// were still in the script's hands until now.
    static void clear_written(const Batch& batch, const QString& folder, std::size_t shown);
    void take_finished(std::size_t index, const QImage& picture);
    void lose_picture(std::size_t index, const QString& reason);
    /// Tells how `batch` ended: with a `reason`, before its time.
    void tell_batch(const Batch& batch, const std::optional<QString>& reason);
    void end_saving(const std::optional<QString>& reason);

    DocumentController* document_;  // Not owned; outlive the studio.
    ViewportGrid* viewports_;
    Phase phase_ = Phase::Idle;
    std::optional<Blender> blender_;
    QImage picture_;
    std::optional<Taken> latest_;    // The picture so far of the render going on.
    std::optional<Taken> finished_;  // The last it has finished.
    std::optional<Scene> kept_;      // What `picture_` was rendered from.
    std::optional<Scene> next_;      // What is being rendered.
    std::optional<Batch> batch_;     // What that is, if a batch.
    QString file_;                   // Where the picture, or the scene, is to go; or empty.
    QString design_;                 // As `name_design` has it.
    bool stopped_ = false;           // `stop` was called on the render going on.
    // Last: destroyed first, ending Blender before the scenes' folders go.
    RenderRun run_;
};

}  // namespace lilivy::ui
