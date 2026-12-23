// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/theme.hpp"

#include <kddockwidgets/Config.h>
#include <kddockwidgets/KDDockWidgets.h>
#include <kddockwidgets/qtwidgets/ViewFactory.h>

#include <QApplication>
#include <QColor>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QStringView>
#include <QStyleHints>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <ranges>
#include <string_view>
#include <utility>

#include "lilivy/ui/icons.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// The body text's size, in pixels: fixed, since the platforms' default
/// point sizes differ (Windows 9 pt, most Linux desktops 10 or 11).
constexpr int kBodyPixels = 12;

/// The name of a token in the style sheet's source (`@bg.panel@`) and in
/// the brand README: the role, in the plan's spelling.
QString token_name(Token token) {
    switch (token) {
        case Token::BgWindow:
            return u"bg.window"_s;
        case Token::BgPanel:
            return u"bg.panel"_s;
        case Token::BgRaised:
            return u"bg.raised"_s;
        case Token::BgInput:
            return u"bg.input"_s;
        case Token::BgHover:
            return u"bg.hover"_s;
        case Token::BgPressed:
            return u"bg.pressed"_s;
        case Token::BgSelected:
            return u"bg.selected"_s;
        case Token::BorderSubtle:
            return u"border.subtle"_s;
        case Token::BorderControl:
            return u"border.control"_s;
        case Token::TextPrimary:
            return u"text.primary"_s;
        case Token::TextSecondary:
            return u"text.secondary"_s;
        case Token::TextTertiary:
            return u"text.tertiary"_s;
        case Token::TextDisabled:
            return u"text.disabled"_s;
        case Token::Accent:
            return u"accent"_s;
        case Token::AccentStrong:
            return u"accent.strong"_s;
        case Token::AccentDim:
            return u"accent.dim"_s;
        case Token::Danger:
            return u"danger"_s;
        case Token::Warning:
            return u"warning"_s;
        case Token::ViewBackground:
            return u"view.background"_s;
        case Token::ViewEdge:
            return u"view.edge"_s;
        case Token::ViewHighlight:
            return u"view.highlight"_s;
        case Token::ViewPicked:
            return u"view.picked"_s;
        case Token::ViewSnap:
            return u"view.snap"_s;
        case Token::ViewGridMinor:
            return u"view.grid.minor"_s;
        case Token::ViewGridMajor:
            return u"view.grid.major"_s;
        case Token::ViewAxisX:
            return u"view.axis.x"_s;
        case Token::ViewAxisY:
            return u"view.axis.y"_s;
    }
    std::unreachable();
}

/// The alpha of the view titles' plate, of 255: 60%.
constexpr int kPlateAlpha = 153;

/// The style sheet, with each colour written as `@<token name>@`.
/// `theme_stylesheet` puts the token's hex in its place; `@fixed@` is the
/// system's fixed-pitch family. `@bg.panel.60@` is the panel colour at
/// 60% (`kPlateAlpha`).
constexpr std::u16string_view kStyleSheet =
    uR"(
#snap_marker { border: 2px solid @view.snap@; background: transparent; }
#snap_label { color: @view.snap@; background: @bg.window@; padding: 1px 3px; }

QToolButton[chip="true"] {
    color: @text.secondary@; background: transparent;
    border: 1px solid @border.control@; border-radius: 2px; padding: 1px 6px;
}
QToolButton[chip="true"]:hover { background: @bg.hover@; }
QToolButton[chip="true"]:checked {
    color: @text.primary@; background: @bg.selected@; border-color: @accent.strong@;
}
QToolButton[chip="true"]:checked:hover { border-color: @text.primary@; }
QToolButton[chip="true"]:focus { border-color: @accent.strong@; }
QToolButton[chip="true"]:disabled { color: @text.disabled@; border-color: @border.subtle@; }

QToolButton[icon_button="true"] {
    background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 2px;
}
QToolButton[icon_button="true"]:hover { background: @bg.hover@; }
QToolButton[icon_button="true"]:pressed { background: @bg.pressed@; }
QToolButton[icon_button="true"]:focus { border-color: @accent.strong@; }

#ribbon_bar {
    background: @bg.panel@; border: none; border-bottom: 1px solid @border.subtle@;
    padding: 0; spacing: 0;
}
#ribbon { background: @bg.panel@; }
#ribbon QToolBar { background: transparent; border: none; padding: 2px 4px; spacing: 2px; }
#ribbon QToolButton {
    color: @text.primary@; font-size: 11px; background: transparent;
    border: 1px solid transparent; border-radius: 4px; padding: 2px 6px;
}
#ribbon QToolButton:hover { background: @bg.hover@; }
#ribbon QToolButton:pressed { background: @bg.pressed@; }
#ribbon QToolButton:focus { border-color: @accent.strong@; }
#ribbon QToolButton:disabled { color: @text.disabled@; }
#quick_divider { background: @border.subtle@; border: none; }
#ribbon_tabs::tab, #view_tabs::tab {
    color: @text.secondary@; background: @bg.raised@; padding: 4px 12px;
    border: none; border-bottom: 2px solid transparent;
}
#ribbon_tabs::tab:hover, #view_tabs::tab:hover { background: @bg.hover@; }
#ribbon_tabs::tab:selected, #view_tabs::tab:selected {
    color: @text.primary@; border-bottom-color: @accent@;
}
#view_title {
    color: @text.secondary@; font-size: 11px; background: @bg.panel.60@;
    border: none; border-radius: 3px; padding: 1px 14px 1px 5px;
}
#view_title:hover { color: @text.primary@; }
#view_title[error="true"] { color: @danger@; }

#properties_label, #render_label { color: @text.secondary@; }
#properties_heading { color: @text.primary@; font-weight: 600; }

#command_log, #command_input { font-family: "@fixed@"; font-size: 12px; }
#command_input {
    background: @bg.input@; border: 1px solid @border.control@; border-radius: 4px;
    padding: 2px 4px;
}
#command_input:focus { border-color: @accent.strong@; }
)";

/// KDDockWidgets' factory of views, with our own icons on the title bars'
/// close and float buttons (the restore button shows the float icon, as in
/// the library). The other buttons keep the library's icons.
class ThemedViewFactory final : public KDDockWidgets::QtWidgets::ViewFactory {
public:
    [[nodiscard]] QIcon iconForButtonType(KDDockWidgets::TitleBarButtonType type,
                                          qreal dpr) const override {
        using KDDockWidgets::TitleBarButtonType;
        switch (type) {
            case TitleBarButtonType::Close:
                return icons_.icon("dock-close");
            case TitleBarButtonType::Float:
            case TitleBarButtonType::Normal:
                return icons_.icon("dock-float");
            case TitleBarButtonType::Minimize:
            case TitleBarButtonType::Maximize:
            case TitleBarButtonType::AutoHide:
            case TitleBarButtonType::UnautoHide:
            case TitleBarButtonType::AllTitleBarButtonTypes:
                return KDDockWidgets::QtWidgets::ViewFactory::iconForButtonType(type, dpr);
        }
        std::unreachable();
    }

private:
    IconSet icons_;
};

/// Each token's colour, in the order `Token` declares them (checked below).
struct TokenColour {
    Token token;
    core::Rgb rgb;
};

constexpr std::array kTokenColours{
    TokenColour{.token = Token::BgWindow, .rgb = {.red = 0x14, .green = 0x18, .blue = 0x0F}},
    TokenColour{.token = Token::BgPanel, .rgb = {.red = 0x1E, .green = 0x24, .blue = 0x16}},
    TokenColour{.token = Token::BgRaised, .rgb = {.red = 0x26, .green = 0x2D, .blue = 0x1C}},
    TokenColour{.token = Token::BgInput, .rgb = {.red = 0x17, .green = 0x1C, .blue = 0x11}},
    TokenColour{.token = Token::BgHover, .rgb = {.red = 0x32, .green = 0x3B, .blue = 0x25}},
    TokenColour{.token = Token::BgPressed, .rgb = {.red = 0x3D, .green = 0x48, .blue = 0x2D}},
    TokenColour{.token = Token::BgSelected, .rgb = {.red = 0x4E, .green = 0x5E, .blue = 0x2E}},
    TokenColour{.token = Token::BorderSubtle, .rgb = {.red = 0x39, .green = 0x43, .blue = 0x2B}},
    TokenColour{.token = Token::BorderControl, .rgb = {.red = 0x70, .green = 0x7E, .blue = 0x55}},
    TokenColour{.token = Token::TextPrimary, .rgb = {.red = 0xF2, .green = 0xEC, .blue = 0xD0}},
    TokenColour{.token = Token::TextSecondary, .rgb = {.red = 0xBD, .green = 0xB9, .blue = 0x9C}},
    TokenColour{.token = Token::TextTertiary, .rgb = {.red = 0x9A, .green = 0x9C, .blue = 0x80}},
    TokenColour{.token = Token::TextDisabled, .rgb = {.red = 0x6B, .green = 0x6F, .blue = 0x58}},
    TokenColour{.token = Token::Accent, .rgb = {.red = 0x9A, .green = 0xAA, .blue = 0x65}},
    TokenColour{.token = Token::AccentStrong, .rgb = {.red = 0xA6, .green = 0xB3, .blue = 0x70}},
    TokenColour{.token = Token::AccentDim, .rgb = {.red = 0x7D, .green = 0x91, .blue = 0x4D}},
    TokenColour{.token = Token::Danger, .rgb = {.red = 0xE5, .green = 0x78, .blue = 0x6A}},
    TokenColour{.token = Token::Warning, .rgb = {.red = 0xD4, .green = 0xAF, .blue = 0x37}},
    TokenColour{.token = Token::ViewBackground, .rgb = {.red = 0x2A, .green = 0x2E, .blue = 0x28}},
    TokenColour{.token = Token::ViewEdge, .rgb = {.red = 0x0F, .green = 0x0F, .blue = 0x12}},
    TokenColour{.token = Token::ViewHighlight, .rgb = {.red = 0xFF, .green = 0xD6, .blue = 0x00}},
    TokenColour{.token = Token::ViewPicked, .rgb = {.red = 0xFF, .green = 0x45, .blue = 0x00}},
    TokenColour{.token = Token::ViewSnap, .rgb = {.red = 0xFF, .green = 0xD0, .blue = 0x00}},
    TokenColour{.token = Token::ViewGridMinor, .rgb = {.red = 0x35, .green = 0x3A, .blue = 0x32}},
    TokenColour{.token = Token::ViewGridMajor, .rgb = {.red = 0x4C, .green = 0x53, .blue = 0x48}},
    TokenColour{.token = Token::ViewAxisX, .rgb = {.red = 0xA8, .green = 0x44, .blue = 0x3F}},
    TokenColour{.token = Token::ViewAxisY, .rgb = {.red = 0x4C, .green = 0x8A, .blue = 0x4C}},
};
static_assert(kTokenColours.size() == kTokens.size());
static_assert(std::ranges::all_of(std::views::iota(std::size_t{0}, kTokenColours.size()),
                                  [](std::size_t index) {
                                      return kTokenColours.at(index).token == kTokens.at(index);
                                  }),
              "kTokenColours lists the tokens in declaration order");

}  // namespace

core::Rgb colour(Token token) noexcept {
    // In range: kTokenColours has a row for every token, in order.
    return kTokenColours.at(std::to_underlying(token)).rgb;
}

QColor qcolour(Token token) {
    const core::Rgb rgb = colour(token);
    return {rgb.red, rgb.green, rgb.blue};
}

QPalette theme_palette() {
    QPalette palette;
    const auto set = [&palette](QPalette::ColorRole role, Token token) {
        palette.setColor(QPalette::All, role, qcolour(token));
    };
    set(QPalette::Window, Token::BgPanel);
    set(QPalette::WindowText, Token::TextPrimary);
    set(QPalette::Base, Token::BgInput);
    set(QPalette::AlternateBase, Token::BgPanel);
    set(QPalette::ToolTipBase, Token::BgRaised);
    set(QPalette::ToolTipText, Token::TextPrimary);
    set(QPalette::PlaceholderText, Token::TextTertiary);
    set(QPalette::Text, Token::TextPrimary);
    set(QPalette::Button, Token::BgRaised);
    set(QPalette::ButtonText, Token::TextPrimary);
    set(QPalette::BrightText, Token::Danger);
    set(QPalette::Light, Token::BgPressed);
    set(QPalette::Midlight, Token::BgHover);
    set(QPalette::Mid, Token::BorderSubtle);
    set(QPalette::Dark, Token::BgWindow);
    set(QPalette::Shadow, Token::BgWindow);
    set(QPalette::Highlight, Token::BgSelected);
    set(QPalette::HighlightedText, Token::TextPrimary);
    set(QPalette::Link, Token::Accent);
    set(QPalette::LinkVisited, Token::AccentDim);
    set(QPalette::Accent, Token::Accent);
    for (const QPalette::ColorRole role :
         {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::PlaceholderText}) {
        palette.setColor(QPalette::Disabled, role, qcolour(Token::TextDisabled));
    }
    return palette;
}

QString theme_stylesheet() {
    QString sheet = QStringView(kStyleSheet).toString();
    // The view titles' plate: the panel colour at 60%, so a title reads over
    // a model behind it.
    const QColor plate = qcolour(Token::BgPanel);
    sheet.replace(u"@bg.panel.60@"_s, u"rgba(%1, %2, %3, %4)"_s.arg(plate.red())
                                          .arg(plate.green())
                                          .arg(plate.blue())
                                          .arg(kPlateAlpha));
    for (const Token token : kTokens) {
        sheet.replace(u'@' + token_name(token) + u'@', qcolour(token).name());
    }
    sheet.replace(u"@fixed@"_s, QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
    return sheet;
}

void apply_theme(QApplication& app) {
    // The string overload: Qt makes the style and owns it.
    if (QApplication::setStyle(u"Fusion"_s) == nullptr) {
        qWarning("Theme: Qt has no Fusion style; the platform's style draws the shell");
    }
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    QApplication::setPalette(theme_palette());
    QFont font = QApplication::font();
    font.setPixelSize(kBodyPixels);
    QApplication::setFont(font);
    app.setStyleSheet(theme_stylesheet());
    // KDDockWidgets takes the factory over and deletes it, as it documents.
    KDDockWidgets::Config::self().setViewFactory(std::make_unique<ThemedViewFactory>().release());
}

}  // namespace lilivy::ui
