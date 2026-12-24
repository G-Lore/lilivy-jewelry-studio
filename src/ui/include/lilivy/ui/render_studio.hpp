// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTemporaryDir>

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
#include "lilivy/ui/render_order.hpp"
#include "lilivy/ui/render_run.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "lilivy/ui/viewport_grid.hpp"

namespace lilivy::ui {

/// Renders the open document with Blender, one picture at a time (ADR028),
/// and keeps the last one made until the next is.
///
/// A render has two parts. First a job on the document's worker ("Render",
/// ADR024) finds Blender, meshes a copy of every object
/// (`geometry::render_mesh`) and writes the scene: for those seconds the
/// document is busy. Then Blender renders what was written, in a process of
/// its own, for as long as it takes, and the document is free: an edit made
/// meanwhile does not reach the picture.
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

    /// Starts a render of the document as it is now (`render_order`), seen as
    /// `settings.view` shows it. With `file`, a `.png` name, the finished
    /// picture is written there too. Returns whether the job started; if not,
    /// `told` has said why: the studio or the document is busy, there is
    /// nothing to render, or `file` cannot be a picture's: its folder is
    /// missing or takes no file, or a file has the name already, which is
    /// never written over without asking.
    bool render(const StudioSettings& settings, const QString& file = {});

    /// Ends what the studio is doing. A render keeps the picture made so far,
    /// if there is one; anything else keeps nothing.
    void stop();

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

    [[nodiscard]] Phase phase() const noexcept { return phase_; }

    /// The last picture made; null before there is one. A render that fails
    /// leaves the one before it.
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
        QString picture;  ///< The file of `picture_`, once it is that.
    };

    void enter(Phase phase);
    /// What the job of a render does, on the worker: finds Blender, unless
    /// `known` is it, then meshes `inputs`, the shapes of `order`, and writes
    /// the scene. What it lands is for `studio`, if it is still there.
    static std::expected<Landing, geometry::GeometryError> prepare(
        const QPointer<RenderStudio>& studio, const std::optional<Blender>& known,
        const RenderOrder& order, std::span<const JobInput> inputs, const render::Shot& shot,
        const render::Look& look, const geometry::Interrupt& interrupt);
    /// The end of a job that made no scene for `error`: a cancel is the
    /// runner's to tell, anything else the studio's.
    static std::expected<Landing, geometry::GeometryError> unprepared(
        const QPointer<RenderStudio>& studio, const geometry::GeometryError& error);
    /// Whether the studio is busy; `told` says with what.
    bool refuses();
    /// Whether the document is, or else the studio: what a job waits for.
    bool refuses_a_job();
    /// Starts the job that asks for `path`, or with none looks for a Blender.
    bool check(const std::optional<QString>& path);
    /// The end of the job of a render: starts Blender on the scene.
    void begin(Scene scene);
    /// The end of what Blender was doing, well or, with a `reason`, not.
    void end(const std::optional<QString>& reason);
    void end_render(const std::optional<QString>& reason);
    void end_saving(const std::optional<QString>& reason);

    DocumentController* document_;  // Not owned; outlive the studio.
    ViewportGrid* viewports_;
    Phase phase_ = Phase::Idle;
    std::optional<Blender> blender_;
    QImage picture_;
    QImage latest_;              // The picture so far of the render going on.
    std::optional<Scene> kept_;  // What `picture_` was rendered from.
    std::optional<Scene> next_;  // What is being rendered.
    QString file_;               // Where the picture, or the scene, is to go; or empty.
    bool whole_ = false;         // `latest_` is the finished picture.
    bool stopped_ = false;       // `stop` was called on the render going on.
    // Last: destroyed first, ending Blender before the scenes' folders go.
    RenderRun run_;
};

}  // namespace lilivy::ui
