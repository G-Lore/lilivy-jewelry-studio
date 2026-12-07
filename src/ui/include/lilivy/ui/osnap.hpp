// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include "lilivy/core/snap.hpp"

namespace lilivy::ui {

/// How near the cursor, in pixels, a point must be drawn to snap to it.
inline constexpr float kSnapRadius = 10.0F;

/// The name a user sees for `kind`: beside the snap marker, and on the
/// Osnap bar's toggle.
[[nodiscard]] QString snap_kind_name(core::SnapKind kind);

}  // namespace lilivy::ui
