// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstddef>
#include <stop_token>

namespace lilivy::geometry {

/// How a long operation of this layer learns that it should stop, and tells
/// how far it has gone: the one object a thread running it shares with the
/// thread that started it (ADR024).
///
/// The operation polls `stopped()`, between its steps and from inside the
/// kernel's own loops, and ends with a `GeometryErrorKind::Cancelled` error
/// once it is true; it reports its progress through `report`, which another
/// thread reads with `fraction()`. Nothing calls back across threads: both
/// sides only read and write values that are safe to share (a
/// `std::stop_token`, atomics).
///
/// An operation made of several kernel runs, each of which counts from 0 to
/// 1 again, says which one it is on with `stage`, so that `fraction()` grows
/// once over the whole operation.
///
/// `report` and `stage` are `const` because an operation takes its
/// `Interrupt` by `const` reference: what they change is the progress, not
/// what the object is. No layer here starts a thread.
class Interrupt final {
public:
    /// An interrupt that stops once a stop is requested through `token`'s
    /// source; with a token that has none, it never stops.
    explicit Interrupt(std::stop_token token) noexcept;

    Interrupt(const Interrupt&) = delete;
    Interrupt& operator=(const Interrupt&) = delete;
    Interrupt(Interrupt&&) = delete;
    Interrupt& operator=(Interrupt&&) = delete;
    ~Interrupt() = default;

    /// Whether a stop has been requested. Safe from any thread.
    [[nodiscard]] bool stopped() const noexcept;

    /// That the current stage is `done` complete, from 0 to 1 (clamped; a
    /// value that is not a number is ignored).
    void report(double done) const noexcept;

    /// That the operation is now on stage `index` of `count`, counted from
    /// 0: a report of `done` from now on means `(index + done) / count` of
    /// the whole. The progress moves to the start of the stage. A `count`
    /// of 0 is ignored, and an `index` past the last is the last. A stage
    /// holds until the next call: an operation of one kernel run (a
    /// boolean) reports into whatever stage its caller set, so a job that
    /// runs several, or reuses an interrupt, sets each stage itself.
    void stage(std::size_t index, std::size_t count) const noexcept;

    /// How much of the operation is done, from 0 to 1. Safe from any thread.
    [[nodiscard]] double fraction() const noexcept;

    /// The interrupt of an operation nobody stops or watches: never stopped,
    /// and it records no progress (`fraction()` stays 0), so that sharing
    /// it between threads shares nothing that changes.
    [[nodiscard]] static const Interrupt& never() noexcept;

private:
    struct Inert {};
    explicit Interrupt(Inert inert) noexcept;

    std::stop_token token_;
    bool records_ = true;
    // The start and the share of the whole of the current stage, and the
    // progress itself. Atomic, so that `fraction()` can be read while
    // another thread reports.
    mutable std::atomic<double> stage_start_{0.0};
    mutable std::atomic<double> stage_share_{1.0};
    mutable std::atomic<double> fraction_{0.0};
};

}  // namespace lilivy::geometry
