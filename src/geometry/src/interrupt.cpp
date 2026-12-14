// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/interrupt.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <stop_token>
#include <utility>

namespace lilivy::geometry {

Interrupt::Interrupt(std::stop_token token) noexcept : token_{std::move(token)} {}

Interrupt::Interrupt(Inert /*inert*/) noexcept : records_{false} {}

bool Interrupt::stopped() const noexcept { return token_.stop_requested(); }

void Interrupt::report(double done) const noexcept {
    if (!records_ || std::isnan(done)) {
        return;
    }
    const double start = stage_start_.load(std::memory_order_relaxed);
    const double share = stage_share_.load(std::memory_order_relaxed);
    fraction_.store(std::clamp(start + (std::clamp(done, 0.0, 1.0) * share), 0.0, 1.0),
                    std::memory_order_relaxed);
}

void Interrupt::stage(std::size_t index, std::size_t count) const noexcept {
    if (!records_ || count == 0) {
        return;
    }
    const auto whole = static_cast<double>(count);
    const auto start = static_cast<double>(std::min(index, count - 1)) / whole;
    stage_start_.store(start, std::memory_order_relaxed);
    stage_share_.store(1.0 / whole, std::memory_order_relaxed);
    fraction_.store(start, std::memory_order_relaxed);
}

double Interrupt::fraction() const noexcept { return fraction_.load(std::memory_order_relaxed); }

const Interrupt& Interrupt::never() noexcept {
    static const Interrupt inert{Inert{}};
    return inert;
}

}  // namespace lilivy::geometry
