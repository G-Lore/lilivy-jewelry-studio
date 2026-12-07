// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QWidget>

#include "lilivy/core/snap.hpp"

namespace lilivy::ui {

/// How near the cursor, in pixels, a point must be drawn to snap to it.
inline constexpr float kSnapRadius = 10.0F;

/// The name a user sees for `kind`: beside the snap marker, and on the
/// Osnap bar's toggle.
[[nodiscard]] QString snap_kind_name(core::SnapKind kind);

/// The status bar's object snaps ("Osnap"): one checkable button per kind,
/// in `core::kSnapKinds` order, each named `osnap_` and the kind in lower
/// case (`osnap_end`, `osnap_centre`), on when its kind is. Which kinds are
/// on is kept with `QSettings` (under `osnap/`), read when a bar is made and
/// written at every toggle, so it outlasts the session; every kind is on
/// until the user turns one off.
class OsnapBar final : public QWidget {
    Q_OBJECT

public:
    OsnapBar();

    /// The kinds turned on.
    [[nodiscard]] core::SnapKindSet kinds() const noexcept { return kinds_; }

Q_SIGNALS:
    /// A toggle turned a kind on or off: `kinds` are those now on.
    void kinds_changed(lilivy::core::SnapKindSet kinds);

private:
    void toggled(core::SnapKind kind, bool on);

    core::SnapKindSet kinds_ = core::SnapKindSet::all();
};

}  // namespace lilivy::ui
