// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QWidget>

#include <optional>
#include <span>

#include "lilivy/core/snap.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/selection.hpp"

namespace lilivy::ui {

/// How near the cursor, in pixels, a point must be drawn to snap to it.
inline constexpr float kSnapRadius = 10.0F;

/// The name a user sees for `kind`: beside the snap marker, and on the
/// Osnap bar's toggle.
[[nodiscard]] QString snap_kind_name(core::SnapKind kind);

/// The point the cursor `request` describes snaps to (`core::find_snap`),
/// within `kSnapRadius` pixels, among the objects `document` shows (a
/// locked one too, which is drawn), of the kinds `kinds`; none if none is
/// in range. The objects `excluded` names offer nothing: what a drag is
/// moving does not snap to itself.
[[nodiscard]] std::optional<core::Snap> snap_at(const geometry::Document& document,
                                                const PickRequest& request, core::SnapKindSet kinds,
                                                std::span<const geometry::ObjectId> excluded = {});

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
