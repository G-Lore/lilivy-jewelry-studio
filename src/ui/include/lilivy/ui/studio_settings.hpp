// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/render/scene.hpp"

namespace lilivy::ui {

/// What the render studio is set to: how the next picture is made.
struct StudioSettings {
    render::ImageSize size;
    render::Look look{};
    /// The metal a plain solid is shown in; none for the alloy the design
    /// uses most (`render_order`).
    std::optional<core::Alloy> metal;
    /// The view whose camera the picture is taken with.
    core::StandardView view = core::StandardView::Perspective;
};

/// The studio at its first use: a 1600 by 1200 picture of the Perspective
/// view, Good, polished, in the white studio on its floor, plain solids in
/// the design's own metal.
[[nodiscard]] StudioSettings default_studio_settings();

/// One of the things the studio can be set to.
enum class StudioChoice : std::uint8_t { View, Size, Quality, Rig, Backdrop, Finish, Metal };

/// Every choice, in the order the Render dock shows them.
inline constexpr std::array kStudioChoices{
    StudioChoice::View,     StudioChoice::Size,   StudioChoice::Quality, StudioChoice::Rig,
    StudioChoice::Backdrop, StudioChoice::Finish, StudioChoice::Metal};

/// One value of a choice: the word that names it on the command line and in
/// the settings, which is never translated, and what a person calls it.
struct StudioOption {
    QString word;
    QString title;
};

/// What the dock offers for `choice`, in order. Every value there is, but
/// for the size, of which any other can be typed.
[[nodiscard]] std::vector<StudioOption> studio_options(StudioChoice choice);

/// The word for what `settings` says of `choice` (`1600x1200`, `draft`,
/// `dark-studio`, `18k-yellow`): what `take_word` reads back.
[[nodiscard]] QString studio_word(const StudioSettings& settings, StudioChoice choice);

/// Sets in `settings` what `word` names, letters in either case, and says
/// which choice that was: no word names a value of two. Why not, for a
/// person to read, if it names none, and then nothing is set.
[[nodiscard]] std::expected<StudioChoice, QString> take_word(StudioSettings& settings,
                                                             const QString& word);

/// The studio as it was last left (`QSettings`, a word under
/// `render/<choice>`), the default for what was never set or cannot be read.
[[nodiscard]] StudioSettings kept_studio_settings();

/// Keeps `settings` for `kept_studio_settings`, in this run and the next.
void keep_studio_settings(const StudioSettings& settings);

}  // namespace lilivy::ui
