// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/geometry_jobs.hpp"

#include <QMetaObject>
#include <QString>
#include <QTimer>

#include <chrono>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <stop_token>
#include <thread>
#include <utility>
#include <vector>

#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/ui/language.hpp"

namespace lilivy::ui {
namespace {

/// How often a job's progress is read and reported.
constexpr std::chrono::milliseconds kProgressPeriod{100};

}  // namespace

GeometryJobs::GeometryJobs() {
    progress_.setInterval(kProgressPeriod);
    connect(&progress_, &QTimer::timeout, this, [this] {
        if (interrupt_) {
            Q_EMIT this->progressed(title_, interrupt_->fraction());
        }
    });
}

GeometryJobs::~GeometryJobs() {
    // Stopped and waited for here, while the interrupt it reads still
    // exists; the outcome, if it posted one, is dropped with the members,
    // and the posted call with this object.
    source_.request_stop();
    if (worker_.joinable()) {
        worker_.join();
    }
}

bool GeometryJobs::start(QString title, std::vector<JobInput> inputs, Job job) {
    if (busy_ || !job) {
        return false;
    }
    busy_ = true;
    title_ = std::move(title);
    source_ = std::stop_source{};
    interrupt_ = std::make_unique<const geometry::Interrupt>(source_.get_token());
    outcome_.reset();
    worker_ = std::jthread([this, inputs = std::move(inputs), job = std::move(job),
                            interrupt = interrupt_.get()]() mutable {
        auto outcome = job(std::span<const JobInput>{inputs}, *interrupt);
        // What the job holds goes on this thread, before the UI thread sees
        // the outcome: its inputs and whatever it captured.
        job = nullptr;
        inputs.clear();
        inputs.shrink_to_fit();
        outcome_ = std::move(outcome);
        QMetaObject::invokeMethod(this, &GeometryJobs::land, Qt::QueuedConnection);
    });
    progress_.start();
    Q_EMIT this->busy_changed(true);
    return true;
}

void GeometryJobs::cancel() noexcept {
    if (busy_) {
        source_.request_stop();
    }
}

void GeometryJobs::land() {
    if (!worker_.joinable()) {
        return;
    }
    worker_.join();
    progress_.stop();
    std::optional<std::expected<Landing, geometry::GeometryError>> outcome =
        std::exchange(outcome_, std::nullopt);
    const bool cancelled = source_.stop_requested();
    interrupt_.reset();
    title_.clear();
    busy_ = false;
    if (cancelled || !outcome) {
        Q_EMIT this->failed(tr("Cancelled"));
    } else if (!*outcome) {
        Q_EMIT this->failed(outcome->error().kind == geometry::GeometryErrorKind::Cancelled
                                ? tr("Cancelled")
                                : translated(outcome->error().message));
    } else if (**outcome) {
        (**outcome)();
    }
    // A landing may have started the next job, which said so itself.
    if (!busy_) {
        Q_EMIT this->busy_changed(false);
    }
}

}  // namespace lilivy::ui
