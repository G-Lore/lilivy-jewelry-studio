// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: an `Interrupt` as the kernel sees it, a
// progress indicator that a kernel algorithm polls for a stop and reports
// its position to.

#include <Message_ProgressIndicator.hxx>
#include <Message_ProgressRange.hxx>
#include <Standard_Handle.hxx>

#include "lilivy/geometry/interrupt.hpp"

namespace lilivy::geometry::detail {

/// The kernel's progress indicator for one `Interrupt`: its break is the
/// interrupt's `stopped()`, and every position the kernel shows is
/// `report`ed. The indicator itself is defined out of line (progress.cpp),
/// so that the clang analyzer's NewDelete check, which misreads the
/// kernel's reference count, never sees one made.
///
/// Keep it alive while the range `start` gives is in use, and do not share
/// it between threads: one indicator, one kernel run at a time.
class Progress final {
public:
    /// Allocates, so make it inside `guarded`.
    explicit Progress(const Interrupt& interrupt);

    /// A range for one kernel run, from position 0: what `Build` takes.
    [[nodiscard]] Message_ProgressRange start();

private:
    opencascade::handle<Message_ProgressIndicator> indicator_;
};

}  // namespace lilivy::geometry::detail
