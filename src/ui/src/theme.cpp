// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/theme.hpp"

#include <kddockwidgets/Config.h>
#include <kddockwidgets/KDDockWidgets.h>
#include <kddockwidgets/core/MainWindow.h>
#include <kddockwidgets/core/View.h>
#include <kddockwidgets/qtcommon/View.h>
#include <kddockwidgets/qtwidgets/ViewFactory.h>

#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QIcon>
#include <QMainWindow>
#include <QSettings>
#include <QString>
#include <QStringView>
#include <QStyleHints>
#include <QtGlobal>
#include <QtLogging>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string_view>
#include <utility>

#include "dock_views.hpp"
#include "lilivy/ui/icons.hpp"
#include "theme_colours.hpp"
#ifdef Q_OS_WIN
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/system_frames.hpp"
#include "window_frame_native.hpp"
#endif

namespace lilivy::ui {
namespace {

using KDDockWidgets::QtCommon::View_qt;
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
        case Token::ViewOutline:
            return u"view.outline"_s;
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
        case Token::ViewHandleX:
            return u"view.handle.x"_s;
        case Token::ViewHandleY:
            return u"view.handle.y"_s;
        case Token::ViewHandleZ:
            return u"view.handle.z"_s;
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
QToolButton[chip="true"]:checked:disabled {
    color: @text.tertiary@; background: transparent; border-color: @accent.dim@;
}

QToolButton[icon_button="true"] {
    background: transparent; border: 1px solid transparent; border-radius: 4px; padding: 2px;
}
QToolButton[icon_button="true"]:hover { background: @bg.hover@; }
QToolButton[icon_button="true"]:pressed { background: @bg.pressed@; }
QToolButton[icon_button="true"]:focus { border-color: @accent.strong@; }

#menus { background: transparent; border: none; }
#menus::item {
    color: @text.primary@; background: transparent; border-radius: 4px; padding: 4px 8px;
}
#menus[dimmed="true"]::item { color: @text.tertiary@; }
#menus::item:selected { color: @text.primary@; background: @bg.hover@; }
#menus::item:pressed { color: @text.primary@; background: @bg.pressed@; }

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

/// KDDockWidgets' factory of views: its docks drawn in the theme's colours
/// (`dock_views.hpp`), with our own icons on the title bars'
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

    // KDDockWidgets takes each view over and deletes it with its controller.
    [[nodiscard]] KDDockWidgets::Core::View* createGroup(
        KDDockWidgets::Core::Group* controller, KDDockWidgets::Core::View* parent) const override {
        return std::make_unique<detail::ThemedGroup>(controller, View_qt::asQWidget(parent))
            .release();
    }

    [[nodiscard]] KDDockWidgets::Core::View* createStack(
        KDDockWidgets::Core::Stack* controller, KDDockWidgets::Core::View* parent) const override {
        return std::make_unique<detail::ThemedStack>(controller, View_qt::asQWidget(parent))
            .release();
    }

    [[nodiscard]] KDDockWidgets::Core::View* createFloatingWindow(
        KDDockWidgets::Core::FloatingWindow* controller, KDDockWidgets::Core::MainWindow* parent,
        Qt::WindowFlags flags) const override {
        auto* const window = qobject_cast<QMainWindow*>(
            View_qt::asQWidget(parent != nullptr ? parent->view() : nullptr));
        return std::make_unique<detail::ThemedFloatingWindow>(controller, window, flags).release();
    }

private:
    IconSet icons_;
};

#ifdef Q_OS_WIN
/// The object name of the application's `SystemFrames`.
constexpr QLatin1StringView kSystemFrames("system_frames");
#endif

/// The theme in use. The application has one, as it has one palette.
Theme& theme_in_use() noexcept {
    static Theme theme = Theme::Green;
    return theme;
}

}  // namespace

QString theme_key(Theme theme) {
    switch (theme) {
        case Theme::Green:
            return u"green"_s;
        case Theme::Dark:
            return u"dark"_s;
        case Theme::Light:
            return u"light"_s;
        case Theme::Gray:
            return u"gray"_s;
        case Theme::Blue:
            return u"blue"_s;
    }
    std::unreachable();
}

QString theme_title(Theme theme) {
    // Each literal is marked where it stands, so that lupdate finds it.
    const auto title = [](const char* text) {
        return QCoreApplication::translate("lilivy::ui::Theme", text);
    };
    switch (theme) {
        case Theme::Green:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Theme", "Green"));
        case Theme::Dark:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Theme", "Dark"));
        case Theme::Light:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Theme", "Light"));
        case Theme::Gray:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Theme", "Gray"));
        case Theme::Blue:
            return title(QT_TRANSLATE_NOOP("lilivy::ui::Theme", "Blue"));
    }
    std::unreachable();
}

Theme theme_from_key(QStringView key) {
    const auto index = static_cast<std::size_t>(std::ranges::distance(
        kThemes.begin(),
        std::ranges::find_if(kThemes, [key](Theme theme) { return theme_key(theme) == key; })));
    return index < kThemes.size() ? kThemes.at(index) : Theme::Green;
}

Theme current_theme() noexcept { return theme_in_use(); }

core::Rgb colour(Token token) noexcept {
    // In range: every theme has a row, and every token one in it, in order.
    return detail::kThemeRows.at(std::to_underlying(current_theme()))
        .colours.at(std::to_underlying(token))
        .rgb;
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

void set_theme(QApplication& app, Theme theme) {
    theme_in_use() = theme;
    QGuiApplication::styleHints()->setColorScheme(theme == Theme::Light ? Qt::ColorScheme::Light
                                                                        : Qt::ColorScheme::Dark);
    QApplication::setPalette(theme_palette());
    app.setStyleSheet(theme_stylesheet());
}

void apply_theme(QApplication& app) {
    // The string overload: Qt makes the style and owns it.
    if (QApplication::setStyle(u"Fusion"_s) == nullptr) {
        qWarning("Theme: Qt has no Fusion style; the platform's style draws the shell");
    }
    QFont font = QApplication::font();
    font.setPixelSize(kBodyPixels);
    QApplication::setFont(font);
    set_theme(app, theme_from_key(QSettings{}.value(kThemeSetting).toString()));
#ifdef Q_OS_WIN
    // One is enough, however often the application is themed.
    if (app.findChild<QObject*>(kSystemFrames, Qt::FindDirectChildrenOnly) == nullptr) {
        make_child<SystemFrames>(app, app, &detail::colour_frame).setObjectName(kSystemFrames);
    }
#endif
    // KDDockWidgets takes the factory over and deletes it, as it documents.
    KDDockWidgets::Config::self().setViewFactory(std::make_unique<ThemedViewFactory>().release());
}

}  // namespace lilivy::ui
