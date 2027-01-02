// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QPalette>
#include <QString>
#include <QStringView>

#include <array>
#include <cstdint>

#include "lilivy/core/colour.hpp"

class QApplication;

namespace lilivy::ui {

/// The interface's colour themes (ADR029), chosen in View > Theme. Green is
/// the brand's, and the first start's.
enum class Theme : std::uint8_t {
    Green,
    Dark,
    Light,
    Gray,
    Blue,
};

/// Every theme, in declaration order, which is the menu's.
inline constexpr std::array kThemes{Theme::Green, Theme::Dark, Theme::Light, Theme::Gray,
                                    Theme::Blue};

/// The setting (`QSettings`) that keeps the theme, by its key.
inline constexpr QStringView kThemeSetting = u"ui/theme";

/// The word a theme is kept under in the settings, never translated: `green`.
[[nodiscard]] QString theme_key(Theme theme);

/// The theme's name as the menu shows it, translated.
[[nodiscard]] QString theme_title(Theme theme);

/// The theme whose key is `key`; Green for any other text, none included.
[[nodiscard]] Theme theme_from_key(QStringView key);

/// The theme in use. For the GUI thread, as everything that reads a colour.
[[nodiscard]] Theme current_theme() noexcept;

/// Changes the whole application to `theme`, at once: the palette, the style
/// sheet and the colour scheme (Light for Light, Dark for the others, which
/// the platform draws window frames in). Changing the palette repaints every
/// widget, the viewports included, and all of them read their colours as
/// they paint. Does not keep the choice (`kThemeSetting`).
void set_theme(QApplication& app, Theme theme);

/// The interface's colours, named by role: one table per theme that the
/// palette, the style sheet, the viewports and the icons all read (ADR018,
/// ADR029). The values, and where they come from, are listed in
/// `docs/brand/README.md`. The names in brackets are Green's.
enum class Token : std::uint8_t {
    BgWindow,        ///< Behind docks; separators, splitter handles.
    BgPanel,         ///< Dock contents, menus (Night).
    BgRaised,        ///< Title bars, tab strips, status bar, headers, buttons (Ink).
    BgInput,         ///< Line edits, table base, command log.
    BgHover,         ///< A hovered button or row.
    BgPressed,       ///< A pressed button.
    BgSelected,      ///< A selected row, selected text, a checked toggle (Moss).
    BorderSubtle,    ///< Dividers and group separators: decorative.
    BorderControl,   ///< The outline of inputs and chips: 3:1 on what they sit on.
    TextPrimary,     ///< Text, and the ink of icons (Petal).
    TextSecondary,   ///< Labels, unchecked toggles, view titles.
    TextTertiary,    ///< Placeholders, hidden layers, hints.
    TextDisabled,    ///< Disabled text and icons.
    Accent,          ///< The accent of icons, a selected tab's underline, links (Leaf).
    AccentStrong,    ///< The focus ring; accent on hover and when checked (Leaf light).
    AccentDim,       ///< Pressed accent (Stem).
    Danger,          ///< Errors: the title of a view that cannot draw.
    Warning,         ///< Warnings (the default layer's gold). Reserved: nothing is drawn in it yet.
    ViewBackground,  ///< The viewports' clear colour: greyer than the chrome.
    ViewEdge,        ///< The borders of faces.
    ViewOutline,     ///< Around a curve whose own colour is lost on the view: 3:1 on it.
    ViewHighlight,   ///< Selected objects.
    ViewPicked,      ///< The overlay: picked edges, point runs.
    ViewSnap,        ///< The snap marker and its label.
    ViewGridMinor,   ///< 1 mm grid lines.
    ViewGridMajor,   ///< 10 mm grid lines.
    ViewAxisX,       ///< The grid's x axis.
    ViewAxisY,       ///< The grid's y axis.
    ViewHandleX,     ///< The gumball's handles, by axis: 3:1 on the view.
    ViewHandleY,
    ViewHandleZ,
};

/// Every token, in declaration order: for whatever walks the table.
inline constexpr std::array kTokens{
    Token::BgWindow,      Token::BgPanel,       Token::BgRaised,       Token::BgInput,
    Token::BgHover,       Token::BgPressed,     Token::BgSelected,     Token::BorderSubtle,
    Token::BorderControl, Token::TextPrimary,   Token::TextSecondary,  Token::TextTertiary,
    Token::TextDisabled,  Token::Accent,        Token::AccentStrong,   Token::AccentDim,
    Token::Danger,        Token::Warning,       Token::ViewBackground, Token::ViewEdge,
    Token::ViewOutline,   Token::ViewHighlight, Token::ViewPicked,     Token::ViewSnap,
    Token::ViewGridMinor, Token::ViewGridMajor, Token::ViewAxisX,      Token::ViewAxisY,
    Token::ViewHandleX,   Token::ViewHandleY,   Token::ViewHandleZ};

/// The token's colour in the current theme.
[[nodiscard]] core::Rgb colour(Token token) noexcept;

/// The token's colour as Qt takes it.
[[nodiscard]] QColor qcolour(Token token);

/// The application palette built from the tokens: Window `BgPanel`, Base
/// `BgInput`, Button `BgRaised`, the text roles `TextPrimary`, Highlight
/// `BgSelected`; the Disabled group's text roles `TextDisabled`.
[[nodiscard]] QPalette theme_palette();

/// The application style sheet, built in code from the tokens. It says only
/// what a palette cannot (a checked chip, an icon button, the viewport
/// titles), and every rule is scoped by an object name (`#view_title`,
/// `#command_input`, …) or a dynamic property (`QToolButton[chip="true"]`),
/// never by a bare type, so that it styles only what asks for it.
[[nodiscard]] QString theme_stylesheet();

/// Themes `app` as it starts: the Fusion style (the same drawing on every
/// platform), the platform's UI font at a fixed pixel size, the theme kept
/// in the settings (`set_theme`), our own icons (`IconSet`) on the close and
/// float buttons of the docks' title bars, and, on Windows, the theme's colours
/// on the frames the system draws (`SystemFrames`). Called once, after the
/// application is named, which says whose settings to read, and KDDockWidgets'
/// front end is chosen (the library's configuration aborts the process
/// without one), and before any widget exists.
void apply_theme(QApplication& app);

}  // namespace lilivy::ui
