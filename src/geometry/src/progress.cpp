// SPDX-License-Identifier: GPL-3.0-or-later
#include "progress.hpp"

#include <Message_ProgressIndicator.hxx>
#include <Message_ProgressRange.hxx>
#include <Message_ProgressScope.hxx>

#include <functional>

#include "lilivy/geometry/interrupt.hpp"
#include "make_handle.hpp"

namespace lilivy::geometry::detail {

namespace {

/// The kernel's view of an `Interrupt`. The kernel calls `UserBreak` from
/// the thread it runs on, and `Show` under the indicator's own mutex: both
/// only touch the interrupt's thread-safe members.
class InterruptIndicator final : public Message_ProgressIndicator {
public:
    explicit InterruptIndicator(const Interrupt& interrupt) : interrupt_{interrupt} {}

protected:
    bool UserBreak() override { return interrupt_.get().stopped(); }

    void Show(const Message_ProgressScope& /*scope*/, const bool /*force*/) override {
        interrupt_.get().report(GetPosition());
    }

private:
    std::reference_wrapper<const Interrupt> interrupt_;
};

}  // namespace

Progress::Progress(const Interrupt& interrupt)
    : indicator_{make_handle<InterruptIndicator>(interrupt)} {}

Message_ProgressRange Progress::start() { return indicator_->Start(); }

}  // namespace lilivy::geometry::detail
