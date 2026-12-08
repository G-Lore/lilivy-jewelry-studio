// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QIcon>

#include <array>
#include <functional>
#include <map>
#include <string>
#include <string_view>

namespace lilivy::ui {

/// The pixel sizes an icon is rendered at, smallest first: 16 for the docks'
/// title-bar buttons (Fusion's small icon size, which KDDockWidgets sizes
/// them by, taking an icon's first size as theirs), 20 for panels, 32 for
/// the ribbon.
inline constexpr int kTitleBarIconSize = 16;
inline constexpr int kPanelIconSize = 20;
inline constexpr int kRibbonIconSize = 32;
inline constexpr std::array kIconSizes{kTitleBarIconSize, kPanelIconSize, kRibbonIconSize};

/// The application's icons: our own SVG drawings under `:/lilivy/icons/`
/// (`src/ui/icons/<name>.svg`), rendered with Qt Svg and tinted with the
/// theme's tokens (ADR017).
///
/// Each file is drawn on a 24-unit grid with one `stroke-width`, on its
/// root group, and two colours: ink (`#262D1C`) and accent (`#7D914D`).
/// `icon` replaces them per state: normal and selected (a selected row of
/// a table), ink `text.primary` and accent `accent`; checked (`QIcon::On`),
/// accent `accent.strong`; disabled, both `text.disabled`. It sets the
/// stroke so that it is drawn 1.5 px wide at 16 and 20 px and 2 px at 32, and
/// renders each size at the device pixel ratio of every screen there is at
/// the first request, into the pixmaps of one `QIcon`.
///
/// An icon is rendered at its first request and kept: one set serves a
/// window. A screen of another pixel ratio attached later gets the kept
/// pixmaps scaled. Owned by whoever shows the icons: the main window holds
/// one, and the theme's dock factory another, which KDDockWidgets keeps
/// until the process exits.
class IconSet {
public:
    /// The icon drawn in `:/lilivy/icons/<name>.svg`; a null icon, with a
    /// warning, if there is no such file or Qt Svg cannot read it.
    [[nodiscard]] QIcon icon(std::string_view name) const;

private:
    mutable std::map<std::string, QIcon, std::less<>> rendered_;
};

}  // namespace lilivy::ui
