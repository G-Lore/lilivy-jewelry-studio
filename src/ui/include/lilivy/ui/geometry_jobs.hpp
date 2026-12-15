// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <thread>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::ui {

/// One object a job works on, made on the UI thread before the job starts:
/// its shape `geometry::isolated` (it shares nothing with the document's),
/// and its display mesh copied.
struct JobInput {
    geometry::ObjectId id;
    geometry::Shape shape;
    core::Mesh mesh;
};

/// What a job hands back to the UI thread: run there once the job is over,
/// it pushes the job's edit, or shows what the job made.
using Landing = std::move_only_function<void()>;

/// Long geometry, run on the worker: given its inputs and the interrupt it
/// polls and reports to, it returns its landing, or why it made nothing. It
/// touches only shapes it owns: its inputs and what it makes from them
/// (ADR024). It never touches the document, a widget or anything else of
/// the UI thread; what it needs of them it captures by value when made.
using Job = std::move_only_function<std::expected<Landing, geometry::GeometryError>(
    std::span<const JobInput>, const geometry::Interrupt&)>;

/// The one worker that runs long geometry off the UI thread, one job at a
/// time (ADR024). Owned by `DocumentController`, whose document is busy
/// exactly while a job runs here.
///
/// A job runs on a `std::jthread` with an `Interrupt` that `cancel` stops.
/// When it ends, its inputs and its own captures are destroyed on the
/// worker, the worker is joined, and only then, on the UI thread, does the
/// runner run the landing, or, if the job failed or was cancelled (a cancel
/// always wins over a landing not yet run), emit `failed`; `busy()` is
/// already false for either, and `busy_changed(false)` follows them.
/// While it runs, `progressed` reports its share done every 100 ms.
///
/// The destructor stops a job that runs and waits for it, and runs no
/// landing.
class GeometryJobs final : public QObject {
    Q_OBJECT

public:
    GeometryJobs();
    GeometryJobs(const GeometryJobs&) = delete;
    GeometryJobs& operator=(const GeometryJobs&) = delete;
    GeometryJobs(GeometryJobs&&) = delete;
    GeometryJobs& operator=(GeometryJobs&&) = delete;
    ~GeometryJobs() override;

    /// Starts `job` on `inputs`, under `title` (for a person: "Difference");
    /// false, and nothing started, if a job runs already or `job` is empty.
    bool start(QString title, std::vector<JobInput> inputs, Job job);

    /// Whether a job runs, from `start` until just before its landing or
    /// its `failed`.
    [[nodiscard]] bool busy() const noexcept { return busy_; }

    /// The title of the job that runs; empty if none does.
    [[nodiscard]] const QString& title() const noexcept { return title_; }

    /// Asks the job that runs, if any, to stop: it ends as soon as it next
    /// polls its interrupt, and lands nothing.
    void cancel() noexcept;

Q_SIGNALS:
    /// A job started (`true`), or ended and was dealt with (`false`; not
    /// sent if its landing started another job, which keeps it busy).
    void busy_changed(bool busy);

    /// How far the job that runs has gone, from 0 to 1, under its title.
    void progressed(const QString& title, double fraction);

    /// The job ended without landing: `reason` is "Cancelled", or why the
    /// geometry refused.
    void failed(const QString& reason);

private:
    /// On the UI thread, once the worker has posted its outcome: joins it,
    /// then lands the job or says why not.
    void land();

    QString title_;
    bool busy_ = false;
    std::stop_source source_;
    // Made on the UI thread before the worker starts, read by both (its
    // atomics), and dropped on the UI thread after the join.
    std::unique_ptr<const geometry::Interrupt> interrupt_;
    // Written by the worker before it posts `land`, read by `land` after
    // the join, which orders the two.
    std::optional<std::expected<Landing, geometry::GeometryError>> outcome_;
    QTimer progress_;
    // Last: destroyed first, so that it is joined before what it reads goes.
    std::jthread worker_;
};

}  // namespace lilivy::ui
