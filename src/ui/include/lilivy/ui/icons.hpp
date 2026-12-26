// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QIcon>

#include <array>
#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace lilivy::ui {

/// The pixel sizes the shell shows icons at, smallest first: 16 for the docks'
/// title-bar buttons (Fusion's small icon size, which KDDockWidgets sizes
/// them by, taking an icon's first size as theirs), 20 for panels, 32 for
/// the ribbon.
inline constexpr int kTitleBarIconSize = 16;
inline constexpr int kPanelIconSize = 20;
inline constexpr int kRibbonIconSize = 32;
inline constexpr std::array kIconSizes{kTitleBarIconSize, kPanelIconSize, kRibbonIconSize};

/// Lilivy's own icon, for its windows: `docs/brand/icon-small.svg` up to 32
/// pixels and `docs/brand/app-icon.svg` above, as the brand asks. `lilivy.exe`
/// carries the same pictures (`src/app/lilivy.ico`).
[[nodiscard]] QIcon application_icon();

/// The pixel sizes `application_icon` holds, smallest first.
inline constexpr std::array kApplicationIconSizes{16, 20, 24, 32, 48, 64, 256};

/// The application's icons: our own SVG drawings under `:/lilivy/icons/`
/// (`src/ui/icons/<name>.svg`), rendered with Qt Svg and tinted with the
/// theme's tokens (ADR017).
///
/// Each file is drawn on a 24-unit grid with one `stroke-width`, on its
/// root group, and two colours: ink (`#262D1C`) and accent (`#7D914D`).
/// An icon is tinted when it is painted, in the theme of that moment
/// (ADR029), so one already on a button follows `set_theme` at its next
/// repaint. The two colours are replaced per state: normal, hovered and
/// selected (a selected row of a table), ink `text.primary` and accent
/// `accent`; checked (`QIcon::On`), accent `accent.strong`; disabled, both
/// `text.disabled`. The stroke is drawn 1.5 px wide below 32 px and 2 px at
/// 32, at the pixel ratio of the screen painted on.
///
/// Each rendering, by theme, size, ratio and state, is made at its first use
/// and kept with the icon. One set serves a window, which owns it; the
/// theme's dock factory holds another, which KDDockWidgets keeps until the
/// process exits. For the GUI thread only.
class IconSet {
public:
    /// The icon drawn in `:/lilivy/icons/<name>.svg`; a null icon, with a
    /// warning, if there is no such file or Qt Svg cannot read it.
    [[nodiscard]] QIcon icon(std::string_view name) const;

private:
    mutable std::map<std::string, QIcon, std::less<>> icons_;
};

}  // namespace lilivy::ui
