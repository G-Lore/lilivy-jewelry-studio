// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QColor>
#include <QPalette>
#include <QString>

#include <array>
#include <cstdint>

#include "lilivy/core/colour.hpp"

class QApplication;

namespace lilivy::ui {

/// The interface's colours, named by role: one table that the palette, the
/// style sheet, the viewports and the icons all read (ADR018). The values
/// are the brand's tones and its "Interface tones" (`docs/brand/README.md`),
/// which that file keeps as the single source.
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
    Danger,          ///< Errors. Reserved: nothing is drawn in it yet.
    Warning,         ///< Warnings (the default layer's gold). Reserved, as Danger.
    ViewBackground,  ///< The viewports' clear colour: greyer than the chrome.
    ViewEdge,        ///< The borders of faces.
    ViewHighlight,   ///< Selected objects.
    ViewPicked,      ///< The overlay: picked edges, point runs.
    ViewSnap,        ///< The snap marker and its label.
    ViewGridMinor,   ///< 1 mm grid lines. Reserved for the grid to come.
    ViewGridMajor,   ///< 10 mm grid lines. Reserved, as ViewGridMinor.
    ViewAxisX,       ///< The grid's x axis. Reserved, as ViewGridMinor.
    ViewAxisY,       ///< The grid's y axis. Reserved, as ViewGridMinor.
};

/// Every token, in declaration order: for whatever walks the table.
inline constexpr std::array kTokens{
    Token::BgWindow,      Token::BgPanel,     Token::BgRaised,       Token::BgInput,
    Token::BgHover,       Token::BgPressed,   Token::BgSelected,     Token::BorderSubtle,
    Token::BorderControl, Token::TextPrimary, Token::TextSecondary,  Token::TextTertiary,
    Token::TextDisabled,  Token::Accent,      Token::AccentStrong,   Token::AccentDim,
    Token::Danger,        Token::Warning,     Token::ViewBackground, Token::ViewEdge,
    Token::ViewHighlight, Token::ViewPicked,  Token::ViewSnap,       Token::ViewGridMinor,
    Token::ViewGridMajor, Token::ViewAxisX,   Token::ViewAxisY};

/// The token's colour.
[[nodiscard]] core::Rgb colour(Token token) noexcept;

/// The token's colour as Qt takes it.
[[nodiscard]] QColor qcolour(Token token);

/// The application palette built from the tokens: Window `BgPanel`, Base
/// `BgInput`, Button `BgRaised`, the text roles `TextPrimary`, Highlight
/// `BgSelected`; the Disabled group's text roles `TextDisabled`.
[[nodiscard]] QPalette theme_palette();

/// The application style sheet, built in code from the tokens. It says only
/// what a palette cannot (a checked chip, an icon button, the viewport
/// labels), and every rule is scoped by an object name (`#view_label`,
/// `#command_input`, …) or a dynamic property (`QToolButton[chip="true"]`),
/// never by a bare type, so that it styles only what asks for it. It also
/// holds the rules for widgets still to come, by the names they will take:
/// `#ribbon`, `#ribbon_tabs`, `#view_tabs` and `#view_title`.
[[nodiscard]] QString theme_stylesheet();

/// Themes `app`: the Fusion style (the same drawing on every platform), the
/// dark colour scheme, `theme_palette`, `theme_stylesheet`, the platform's UI
/// font at a fixed pixel size, and our own icons (`IconSet`) on the close and
/// float buttons of the docks' title bars. Called once, after KDDockWidgets'
/// front end is chosen (the library's configuration aborts the process
/// without one) and before any widget exists. Dark only: there is no light theme (ADR018).
void apply_theme(QApplication& app);

}  // namespace lilivy::ui
