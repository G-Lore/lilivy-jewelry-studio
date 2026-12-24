// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QStringList>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/ui/studio_settings.hpp"

namespace lilivy::ui {

/// What the pictures of a batch differ in.
enum class BatchKind : std::uint8_t {
    Views,      ///< Every view chosen, in every metal chosen.
    Turntable,  ///< One view, carried round the design in even steps.
};

inline constexpr std::size_t kMinFrames = 2;
/// A degree apart.
inline constexpr std::size_t kMaxFrames = 360;
/// Ten degrees apart.
inline constexpr std::size_t kDefaultFrames = 36;

/// What a batch is set to, besides what each of its pictures is
/// (`StudioSettings`).
struct BatchSettings {
    std::vector<core::StandardView> views{core::StandardView::Perspective};
    /// The metals every metal object is shown in; none for the design's own.
    std::vector<std::optional<core::Alloy>> metals{std::nullopt};
    /// How many pictures a turntable has, from `kMinFrames` to `kMaxFrames`.
    std::size_t frames = kDefaultFrames;
    /// Where the pictures are written.
    QString folder;
};

/// A batch as it is asked for.
struct BatchOrder {
    BatchKind kind = BatchKind::Views;
    BatchSettings settings;
    /// Whether files that have the pictures' names already are written over:
    /// only once the user has said so.
    bool replace = false;
};

/// One picture of a batch, and the name of its file.
struct BatchPicture {
    QString file;
    core::StandardView view = core::StandardView::Perspective;
    std::optional<core::Alloy> metal;
    /// How far the view is carried round the design, in radians,
    /// counter-clockwise from above.
    float turn = 0.0F;
};

/// The pictures of a batch, in the order they are made, each with a name of
/// its own that begins with `design`: every metal of the first view, then of
/// the next (`ring-top.png`, `ring-top-18k-white.png`); or the steps of a
/// turntable of `turned`, whose last is a step short of the first
/// (`ring-turntable-001.png`).
[[nodiscard]] std::vector<BatchPicture> batch_pictures(BatchKind kind,
                                                       const BatchSettings& settings,
                                                       core::StandardView turned,
                                                       const QString& design);

/// The names among those of `pictures` that `folder` has already.
[[nodiscard]] QStringList files_there(std::span<const BatchPicture> pictures,
                                      const QString& folder);

/// The batch as the dock last left it (`QSettings`, under `render/`), the
/// default for what was never set or cannot be read.
[[nodiscard]] BatchSettings kept_batch_settings();

/// Keeps `settings` for `kept_batch_settings`, in this run and the next.
void keep_batch_settings(const BatchSettings& settings);

}  // namespace lilivy::ui
