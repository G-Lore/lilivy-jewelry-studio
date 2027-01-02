// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/theme.hpp"

#include <kddockwidgets/Config.h>
#include <kddockwidgets/KDDockWidgets.h>
#include <kddockwidgets/core/ViewFactory.h>
#include <kddockwidgets/qtwidgets/views/DockWidget.h>
#include <kddockwidgets/qtwidgets/views/Group.h>
#include <kddockwidgets/qtwidgets/views/MainWindow.h>
#include <kddockwidgets/qtwidgets/views/TitleBar.h>

#include <QApplication>
#include <QColor>
#include <QCoreApplication>
#include <QIcon>
#include <QImage>
#include <QObject>
#include <QPalette>
#include <QPixmap>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QSettings>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QStyle>
#include <QTest>
#include <QToolButton>
#include <QWidget>
#include <QtLogging>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/make_child.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

// WCAG 2's minimums: body text, and a control's outline.
constexpr double kTextContrast = 4.5;
constexpr double kOutlineContrast = 3.0;

QApplication& application() {
    auto* const app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (app == nullptr) {
        qFatal("The tests run in a QApplication");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return *app;
}

double contrast(Token foreground, Token background) {
    return core::contrast_ratio(colour(foreground), colour(background));
}

class ThemeTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // The other tests expect the green theme, and no setting.
    void cleanup() {
        QSettings{}.clear();
        set_theme(application(), Theme::Green);
    }

    // tests/ui/main.cpp themes the application as src/app/main.cpp does.
    void application_is_fusion_with_the_token_palette() {
        // With a style sheet set, the application's style is Qt's style
        // sheet style, which wraps the real one and has no name: the real
        // one shows while the sheet is away.
        const QString sheet = application().styleSheet();
        QVERIFY(!sheet.isEmpty());
        application().setStyleSheet({});
        const QString style = QApplication::style()->name().toLower();
        application().setStyleSheet(sheet);
        QCOMPARE(style, u"fusion"_s);
        const QPalette palette = QApplication::palette();
        QCOMPARE(palette.color(QPalette::Window), qcolour(Token::BgPanel));
        QCOMPARE(palette.color(QPalette::Base), qcolour(Token::BgInput));
        QCOMPARE(palette.color(QPalette::Text), qcolour(Token::TextPrimary));
        QCOMPARE(palette.color(QPalette::Disabled, QPalette::Text), qcolour(Token::TextDisabled));
    }

    // Every theme's key names it, and any other text is the green theme's:
    // the first start, or a settings file from a later Lilivy.
    void theme_keys_round_trip() {
        for (const Theme theme : kThemes) {
            QCOMPARE(theme_from_key(theme_key(theme)), theme);
            QVERIFY(!theme_title(theme).isEmpty());
        }
        QCOMPARE(theme_from_key(u"solarized"), Theme::Green);
        QCOMPARE(theme_from_key({}), Theme::Green);
    }

    // The application starts in the theme the settings keep, and in green
    // when they keep none, or one it does not know.
    void application_starts_in_the_kept_theme() {
        QSettings{}.setValue(kThemeSetting, u"blue"_s);
        apply_theme(application());
        QCOMPARE(current_theme(), Theme::Blue);
        QCOMPARE(QApplication::palette().color(QPalette::Window), QColor(0x00, 0x1C, 0x40));
        QSettings{}.setValue(kThemeSetting, u"solarized"_s);
        apply_theme(application());
        QCOMPARE(current_theme(), Theme::Green);
        QSettings{}.remove(kThemeSetting);
        set_theme(application(), Theme::Gray);
        apply_theme(application());
        QCOMPARE(current_theme(), Theme::Green);
    }

    // A theme changes the palette, the style sheet and the colour scheme
    // together, and is not kept by it.
    void set_theme_changes_the_application() {
        for (const Theme theme : kThemes) {
            set_theme(application(), theme);
            QCOMPARE(current_theme(), theme);
            QCOMPARE(QApplication::palette().color(QPalette::Window), qcolour(Token::BgPanel));
            QVERIFY(application().styleSheet().contains(qcolour(Token::AccentStrong).name()));
        }
        QVERIFY(!QSettings{}.contains(kThemeSetting));
    }

    // In every theme, every text token reads at 4.5:1 or more on each
    // surface it is set on, a control's outline at 3:1 against what it sits
    // on, and what the views mark at 3:1 against their background. Disabled
    // text is exempt in WCAG, and is not checked.
    void text_tokens_meet_wcag() {
        struct Pair {
            Token foreground;
            Token background;
            double least;
        };
        std::vector<Pair> pairs;
        for (const Token text : {Token::TextPrimary, Token::TextSecondary, Token::TextTertiary}) {
            for (const Token surface : {Token::BgPanel, Token::BgRaised, Token::BgInput}) {
                pairs.push_back({text, surface, kTextContrast});
            }
        }
        for (const Token surface : {Token::BgSelected, Token::BgHover, Token::BgPressed}) {
            pairs.push_back({Token::TextPrimary, surface, kTextContrast});
        }
        for (const Token text : {Token::Accent, Token::Danger, Token::Warning}) {
            pairs.push_back({text, Token::BgPanel, kTextContrast});
            pairs.push_back({text, Token::BgInput, kTextContrast});
        }
        // A hovered tab or chip, a view's title, also of one that cannot draw,
        // and the snap marker's label.
        pairs.push_back({Token::TextSecondary, Token::BgHover, kTextContrast});
        pairs.push_back({Token::TextSecondary, Token::ViewBackground, kTextContrast});
        pairs.push_back({Token::Danger, Token::ViewBackground, kTextContrast});
        pairs.push_back({Token::ViewSnap, Token::BgWindow, kTextContrast});
        pairs.push_back({Token::BorderControl, Token::BgPanel, kOutlineContrast});
        pairs.push_back({Token::BorderControl, Token::BgInput, kOutlineContrast});
        // A chip that is chosen while it is off: what comes back with it.
        pairs.push_back({Token::AccentDim, Token::BgPanel, kOutlineContrast});
        for (const Token mark :
             {Token::ViewOutline, Token::ViewHighlight, Token::ViewPicked, Token::ViewSnap,
              Token::ViewHandleX, Token::ViewHandleY, Token::ViewHandleZ}) {
            pairs.push_back({mark, Token::ViewBackground, kOutlineContrast});
        }
        for (const Theme theme : kThemes) {
            set_theme(application(), theme);
            for (const Pair& pair : pairs) {
                const double ratio = contrast(pair.foreground, pair.background);
                QVERIFY2(ratio >= pair.least,
                         qPrintable(u"%1: token %2 on token %3: %4"_s.arg(theme_key(theme))
                                        .arg(std::to_underlying(pair.foreground))
                                        .arg(std::to_underlying(pair.background))
                                        .arg(ratio)));
            }
        }
    }

    // A chosen chip that is disabled, as the grid step is while Grid Snap is
    // off (#199), says which comes back: nothing fills it, its outline is not
    // that of the others, and its text reads on what is behind it.
    void a_chosen_chip_reads_while_it_is_off() {
        QWidget bar;
        bar.resize(120, 40);
        const auto add = [&bar](int x, bool chosen) -> QToolButton& {
            auto& chip = make_child<QToolButton>(bar);
            chip.setText(u"HHHH"_s);
            chip.setCheckable(true);
            chip.setChecked(chosen);
            chip.setEnabled(false);
            chip.setProperty("chip", true);
            chip.setGeometry(x, 5, 50, 30);
            return chip;
        };
        const QToolButton& chosen = add(5, true);
        const QToolButton& other = add(65, false);
        for (const Theme theme : kThemes) {
            set_theme(application(), theme);
            const QImage drawn = bar.grab().toImage();
            const double ratio = drawn.devicePixelRatio();
            const auto at = [&drawn, ratio](const QWidget& chip, QPoint inside) {
                const QPointF point = QPointF(chip.pos() + inside) * ratio;
                return drawn.pixelColor(point.toPoint());
            };
            const QString name = theme_key(theme);
            QCOMPARE(at(chosen, {3, 15}), qcolour(Token::BgPanel));
            QCOMPARE(at(chosen, {0, 15}), qcolour(Token::AccentDim));
            QCOMPARE(at(other, {0, 15}), qcolour(Token::BorderSubtle));
            // The letters' strokes, where they cover a whole pixel.
            double best = 1.0;
            for (int y = 5; y < 25; ++y) {
                for (int x = 3; x < 47; ++x) {
                    const QColor pixel = at(chosen, {x, y});
                    best = std::max(best, core::contrast_ratio(
                                              {.red = static_cast<std::uint8_t>(pixel.red()),
                                               .green = static_cast<std::uint8_t>(pixel.green()),
                                               .blue = static_cast<std::uint8_t>(pixel.blue())},
                                              colour(Token::BgPanel)));
                }
            }
            QVERIFY2(best >= kOutlineContrast, qPrintable(u"%1: %2"_s.arg(name).arg(best)));
        }
    }

    // A dock's body is the panel's colour and the line around it the subtle
    // border's (#63), in a window that was there before the theme changed:
    // KDDockWidgets draws neither, its views being ours.
    void docks_take_the_theme() {
        using KDDockWidgets::QtWidgets::DockWidget;
        KDDockWidgets::QtWidgets::MainWindow window(
            u"themed_window"_s, KDDockWidgets::MainWindowOption_HasCentralWidget);
        // After the window, so deleted before the layout that holds it, as
        // MainWindow does with its docks.
        DockWidget dock(u"themed"_s);
        dock.setWidget(&make_child<QWidget>(dock));
        window.addDockWidget(&dock, KDDockWidgets::Location_OnLeft);
        window.resize(400, 300);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QWidget* group = dock.parentWidget();
        while (group != nullptr &&
               qobject_cast<KDDockWidgets::QtWidgets::Group*>(group) == nullptr) {
            group = group->parentWidget();
        }
        QVERIFY(group != nullptr);
        for (const Theme theme : {Theme::Green, Theme::Light, Theme::Blue}) {
            set_theme(application(), theme);
            const QColor border = qcolour(Token::BorderSubtle);
            const QColor body = qcolour(Token::BgPanel);
            // 1.5 is Windows' 150 %, where a line may miss a device pixel.
            for (const double ratio : {1.0, 1.5}) {
                QImage drawn((group->size().toSizeF() * ratio).toSize(), QImage::Format_RGB32);
                drawn.setDevicePixelRatio(ratio);
                group->render(&drawn);
                const int middle = drawn.height() / 2;
                QCOMPARE(drawn.pixelColor(0, middle), border);
                QCOMPARE(drawn.pixelColor(drawn.width() - 1, middle), border);
                QCOMPARE(drawn.pixelColor(drawn.width() / 2, drawn.height() - 1), border);
                // From the line inwards: the frame of the pane, then the contents.
                for (int x = static_cast<int>(std::ceil(ratio)); x < drawn.width() / 2; ++x) {
                    QCOMPARE(drawn.pixelColor(x, middle), body);
                }
            }
        }
    }

    // A dock floating in a window of its own has the same line around that
    // window, and only that one: the pane inside draws none.
    void floating_docks_take_the_theme() {
        using KDDockWidgets::QtWidgets::DockWidget;
        DockWidget dock(u"floating"_s);
        dock.setWidget(&make_child<QWidget>(dock));
        dock.resize(300, 200);
        dock.open();
        QWidget* const window = dock.QWidget::window();
        QVERIFY(window != &dock);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        for (const Theme theme : {Theme::Green, Theme::Light, Theme::Blue}) {
            set_theme(application(), theme);
            const QColor border = qcolour(Token::BorderSubtle);
            QImage drawn(window->size(), QImage::Format_RGB32);
            window->render(&drawn);
            const int middle = drawn.height() / 2;
            QCOMPARE(drawn.pixelColor(0, middle), border);
            QCOMPARE(drawn.pixelColor(drawn.width() - 1, middle), border);
            QCOMPARE(drawn.pixelColor(drawn.width() / 2, drawn.height() - 1), border);
            for (int x = 1; x < drawn.width() / 2; ++x) {
                QCOMPARE(drawn.pixelColor(x, middle), qcolour(Token::BgPanel));
            }
        }
    }

    // A floating dock's title bar follows the theme too, from one to the next
    // while it floats: its body is the panel's colour, and the letters of its
    // title go most of the way to the primary text's (they are thinner than a
    // pixel here and there).
    void floating_title_bars_take_the_theme() {
        using KDDockWidgets::QtWidgets::DockWidget;
        DockWidget dock(u"floating_title"_s);
        dock.setTitle(u"HHHH"_s);
        dock.setWidget(&make_child<QWidget>(dock));
        dock.resize(400, 200);
        dock.open();
        QWidget* const window = dock.QWidget::window();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        const QWidget* bar = nullptr;
        for (const auto* const each : window->findChildren<KDDockWidgets::QtWidgets::TitleBar*>()) {
            if (each->QWidget::isVisible()) {
                bar = each;
            }
        }
        QVERIFY(bar != nullptr);
        for (const Theme theme : {Theme::Green, Theme::Light, Theme::Blue}) {
            set_theme(application(), theme);
            QImage drawn(window->size(), QImage::Format_RGB32);
            window->render(&drawn);
            const QImage title = drawn.copy(QRect(bar->mapTo(window, QPoint()), bar->size()));
            const int body = qcolour(Token::BgPanel).lightness();
            const int whole = qcolour(Token::TextPrimary).lightness() - body;
            int most = 0;  // In hundredths of the way from the body to the text.
            for (int y = 2; y < title.height(); ++y) {
                for (int x = 2; x < title.width() / 2; ++x) {
                    const int step = title.pixelColor(x, y).lightness() - body;
                    most = std::max(most, step * 100 / whole);
                }
            }
            QCOMPARE(title.pixelColor(title.width() / 2, title.height() / 2),
                     qcolour(Token::BgPanel));
            QVERIFY2(most > 60 && most <= 100,
                     qPrintable(u"%1: %2 %"_s.arg(theme_key(theme)).arg(most)));
        }
    }

    // The docks' title bars show our close and float icons: KDDockWidgets'
    // factory of views is ours, and gives the same pixels as IconSet. The
    // restore button shares the float icon, as in the library. Their first size
    // is the one KDDockWidgets draws them at: the title-bar size, so that
    // nothing is scaled down.
    void dock_buttons_show_our_icons() {
        using KDDockWidgets::TitleBarButtonType;
        const KDDockWidgets::Core::ViewFactory* factory =
            KDDockWidgets::Config::self().viewFactory();
        QVERIFY(factory != nullptr);
        const IconSet icons;
        const QSize size(kIconSizes.front(), kIconSizes.front());
        const auto pixels = [&size](const QIcon& icon) { return icon.pixmap(size, 1.0).toImage(); };
        QCOMPARE(pixels(factory->iconForButtonType(TitleBarButtonType::Close, 1.0)),
                 pixels(icons.icon("dock-close")));
        QCOMPARE(pixels(factory->iconForButtonType(TitleBarButtonType::Float, 1.0)),
                 pixels(icons.icon("dock-float")));
        QCOMPARE(pixels(factory->iconForButtonType(TitleBarButtonType::Normal, 1.0)),
                 pixels(icons.icon("dock-float")));
        QCOMPARE(
            factory->iconForButtonType(TitleBarButtonType::Close, 1.0).availableSizes().value(0),
            QSize(kTitleBarIconSize, kTitleBarIconSize));
    }

    // Every rule of the style sheet names an object or a dynamic property:
    // a bare type would restyle every widget of it, and with it whole
    // families of sub-controls the palette already draws.
    void style_sheet_rules_are_scoped() {
        const QString sheet = theme_stylesheet();
        QVERIFY(!sheet.contains(u'@'));  // every token name was replaced
        const QStringList rules = sheet.split(u'}', Qt::SkipEmptyParts);
        int selectors = 0;
        for (const QString& rule : rules) {
            const qsizetype brace = rule.indexOf(u'{');
            if (brace < 0) {
                QVERIFY2(rule.trimmed().isEmpty(), qPrintable(rule));
                continue;
            }
            for (const QString& selector : rule.left(brace).split(u',')) {
                const QString trimmed = selector.trimmed();
                QVERIFY2(trimmed.startsWith(u'#') || trimmed.contains(u'['),
                         qPrintable(u"unscoped selector: "_s + trimmed));
                ++selectors;
            }
        }
        QVERIFY(selectors > 0);
    }
};

}  // namespace

std::unique_ptr<QObject> make_theme_tests() { return std::make_unique<ThemeTest>(); }

}  // namespace lilivy::ui::test

#include "theme_test.moc"
