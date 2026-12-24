// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QImage>
#include <QLatin1StringView>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "lilivy/render/progress.hpp"
#include "lilivy/render/scene.hpp"
#include "lilivy/ui/blender.hpp"

namespace lilivy::ui {

/// Runs Blender on a folder `render::write_scene` filled, one render at a
/// time, and tells how it goes (ADR028). Blender works in a process of its
/// own: the document is not busy meanwhile, and a crash there ends the
/// render and nothing else.
///
/// A render that starts ends with exactly one `finished` or `failed`. By
/// then the process is gone and holds no file, `busy()` is false, and
/// another may start. (A Blender started through a script of the user's has
/// been killed with it, and may take a moment more to go.) A slot may start, stop or cancel a
/// render, and may handle events (show a dialog, say), but not destroy this object.
///
/// The folder is the caller's, to delete when it is done with the pictures:
/// besides the pictures, a render leaves its script and working files there.
///
/// The destructor ends a render that runs, waits for its process to go, and
/// emits nothing.
class RenderRun final : public QObject {
    Q_OBJECT

public:
    RenderRun();
    RenderRun(const RenderRun&) = delete;
    RenderRun& operator=(const RenderRun&) = delete;
    RenderRun(RenderRun&&) = delete;
    RenderRun& operator=(RenderRun&&) = delete;
    ~RenderRun() override;

    /// Starts rendering the scene in `folder`, whose shots are `shots`
    /// (`RenderScene::shots`). Why not, for a person to read, if a render
    /// runs already, there is no shot, or the script cannot be put in the
    /// folder. A Blender that does not start is told by `failed`.
    [[nodiscard]] std::expected<void, QString> start(const Blender& blender, const QString& folder,
                                                     std::span<const render::Shot> shots);

    /// The file `save_blend` has Blender make in the scene's folder.
    static constexpr QLatin1StringView kBlendFile{"scene.blend"};

    /// Has Blender save the scene in `folder` as a file of its own instead of
    /// rendering it: `kBlendFile` there, set to show the shot at place `shot`,
    /// for going on by hand in Blender. One already there is replaced. It runs and ends
    /// as a render does, but tells of no progress and no picture, and `stop`
    /// ends it as `cancel` does. Why not, for a person to read, if a render
    /// runs already or the folder cannot be written in.
    [[nodiscard]] std::expected<void, QString> save_blend(const Blender& blender,
                                                          const QString& folder, std::size_t shot);

    /// The file in `folder` that holds the picture of the shot at place `shot`:
    /// the one `shot_done` told of if it is `finished`, else the last that
    /// `preview` did. A finished picture that another program keeps from its
    /// place, `shot<n>.png`, is in `finished<n>.png` until it can be put there.
    [[nodiscard]] static QString picture_file(const QString& folder, std::size_t shot,
                                              bool finished);

    /// Whether a render runs, from `start` until just before its `finished`
    /// or its `failed`.
    [[nodiscard]] bool busy() const noexcept { return busy_; }

    /// Ends the render that runs, if any, and keeps what it has made: the
    /// last picture of the shot it was on, and those before it, stay in the
    /// folder, and it is `finished`. With no picture yet it has `failed`.
    /// What was rendered since the last picture is lost. A picture that
    /// another program kept from us is told of now if it can be.
    void stop();

    /// Ends the render that runs, if any, and keeps nothing: it tells of no
    /// more pictures, and has `failed` ("Cancelled"). A cancel wins over a
    /// stop asked for before it.
    void cancel();

    /// How long Blender may say nothing before it is taken for stuck and
    /// ended. The script speaks after each batch of samples, whose time goes
    /// by the picture's size and the computer, so this goes by the largest
    /// shot, with room for a computer ten times as slow as the one measured
    /// (ADR028). It is for the render nobody watches: anybody who does can
    /// stop it.
    [[nodiscard]] static std::chrono::milliseconds stall_limit(
        std::span<const render::Shot> shots) noexcept;

    /// Puts `limit` in place of `stall_limit` for the renders started from
    /// now on.
    void set_stall_limit(std::chrono::milliseconds limit) noexcept { own_limit_ = limit; }

Q_SIGNALS:
    /// How far the render has gone, from 0 to 1 over all its shots; it only
    /// grows. At 1 the last picture is still to be made.
    void progressed(double fraction);

    /// The picture so far of the shot at place `shot`, counted from 0.
    void preview(std::size_t shot, const QImage& picture);

    /// A shot is finished: `picture` is what its file holds (`picture_file`).
    void shot_done(std::size_t shot, const QImage& picture);

    /// A shot has failed, for `reason`, and will have no `shot_done`: those
    /// after it are still made, and then the render has `failed`.
    void shot_failed(std::size_t shot, const QString& reason);

    /// The render is over: every shot is done, or `stop` was called and at
    /// least one picture is kept.
    void finished();

    /// The render ended without all its pictures, for `reason`: the last error
    /// Blender printed if it ended with one, which need not be about the first
    /// shot that `shot_failed` told of. Those told of by
    /// `shot_done` are whole.
    void failed(const QString& reason);

private:
    /// Why we ended the process ourselves.
    enum class Ending : std::uint8_t { None, Stopped, Cancelled, GivenUp };

    struct ShotState {
        render::ImageSize size;
        bool whole = false;     ///< Its file holds the finished picture.
        bool waiting = false;   ///< That one is not in its place yet.
        bool owed = false;      ///< Its file holds a picture not told of yet.
        bool pictured = false;  ///< Some picture of it has been told of.
        bool done = false;      ///< Its finished picture has been told of.
        bool failed = false;    ///< It has been told of as failed.
    };

    /// How the process ended, by itself or not.
    struct Exit {
        int code;
        QProcess::ExitStatus status;
    };

    /// Starts Blender on the scene in `folder`, for its `shots` or, with none,
    /// to save it (`save_blend`), as `asked` of the script: it is given up after a silence of
    /// `limit`. Why not, if the script cannot be put in the folder.
    [[nodiscard]] std::expected<void, QString> launch(const Blender& blender, const QString& folder,
                                                      std::vector<ShotState> shots,
                                                      const QStringList& asked,
                                                      std::chrono::milliseconds limit);
    /// Whether what Blender was started for is there: every shot's finished
    /// picture, or the file it was to save.
    [[nodiscard]] bool all_made() const;
    /// Reads the whole lines Blender has printed, and has `settle` called if
    /// the process is gone. Called again from within itself, by a
    /// slot that handles events, it leaves the lines to the call under way,
    /// so that they are read in order and the end is told last.
    void read_output();
    /// Tells how the render ended, once the process is gone and all it
    /// printed is read.
    void settle();
    void read_line(std::string_view line);
    /// Whether what Blender has done no longer counts. After a stop, what it
    /// had done by then still does.
    [[nodiscard]] bool tells_nothing() const noexcept {
        return ending_ == Ending::Cancelled || ending_ == Ending::GivenUp;
    }
    void take_progress(const render::Progress& progress);
    /// Tells of the finished pictures still owed: another program had them
    /// open, and may have closed them since.
    void tell_late();
    /// Tells of the picture in the shot's file. A file that cannot be opened
    /// just now stays owed; one that holds no picture is passed over, or, if
    /// it should be the finished one, fails the shot.
    void tell_picture(std::size_t index);
    /// Takes the shot for failed, unless it already is or is done.
    void fail_shot(std::size_t index, const QString& reason);
    /// Tells of every picture still owed, now that the process is gone. Waits
    /// a little for a file another program holds; a finished one that it never
    /// lets go fails its shot.
    void tell_owed();
    /// Ends the process, for a render that cannot go on, for `reason`.
    void give_up(const QString& reason);
    /// Why the process that ended by itself failed; none if it did not.
    [[nodiscard]] std::optional<QString> failure_of(const Exit& gone) const;
    /// The process is gone: tells how the render ended, `failure` being why
    /// the process failed, if it did.
    void conclude(const std::optional<QString>& failure);

    QProcess process_;
    QTimer watch_;
    std::optional<std::chrono::milliseconds> own_limit_;

    bool busy_ = false;
    QString folder_;
    std::vector<ShotState> shots_;  // None for a scene that is saved.
    double fraction_ = 0.0;
    QByteArray unread_;         // What Blender has printed and we have not read.
    bool reading_ = false;      // `read_output` is under way.
    std::optional<Exit> exit_;  // Once the process is gone, until it is told.
    QString error_;             // The reason in the last Python error printed.
    QString shot_error_;        // Why the first shot that failed did.
    int quiet_ticks_ = 0;       // Of `watch_`, since Blender last printed.
    Ending ending_ = Ending::None;
    QString given_up_;  // Why, when `ending_` is GivenUp.
};

}  // namespace lilivy::ui
