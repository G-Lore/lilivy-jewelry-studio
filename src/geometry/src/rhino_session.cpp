// SPDX-License-Identifier: GPL-3.0-or-later
#include "rhino_include.hpp"

#include <mutex>

namespace lilivy::geometry::detail {

void rhino_session() noexcept {
    // ON::Begin keeps its own status flag, but not atomically: once_flag is
    // what makes a second, concurrent call wait instead of racing it.
    static std::once_flag started;
    std::call_once(started, [] { ON::Begin(); });
}

}  // namespace lilivy::geometry::detail
