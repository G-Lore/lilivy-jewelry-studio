// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/theme.hpp"

#include <kddockwidgets/Config.h>
#include <kddockwidgets/KDDockWidgets.h>
#include <kddockwidgets/core/ViewFactory.h>

#include <QApplication>
#include <QCoreApplication>
#include <QIcon>
#include <QImage>
#include <QObject>
#include <QPalette>
#include <QPixmap>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QStyle>
#include <QTest>

#include <utility>

#include "lilivy/core/colour.hpp"
#include "lilivy/ui/icons.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

// WCAG 2's minimums: body text, and a control's outline.
constexpr double kTextContrast = 4.5;
constexpr double kOutlineContrast = 3.0;

double contrast(Token foreground, Token background) {
    return core::contrast_ratio(colour(foreground), colour(background));
}

class ThemeTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // tests/ui/main.cpp themes the application as src/app/main.cpp does.
    void application_is_fusion_with_the_token_palette() {
        // With a style sheet set, the application's style is Qt's style
        // sheet style, which wraps the real one and has no name: the real
        // one shows while the sheet is away.
        auto* application = qobject_cast<QApplication*>(QCoreApplication::instance());
        QVERIFY(application != nullptr);
        const QString sheet = application->styleSheet();
        QVERIFY(!sheet.isEmpty());
        application->setStyleSheet({});
        const QString style = QApplication::style()->name().toLower();
        application->setStyleSheet(sheet);
        QCOMPARE(style, u"fusion"_s);
        const QPalette palette = QApplication::palette();
        QCOMPARE(palette.color(QPalette::Window), qcolour(Token::BgPanel));
        QCOMPARE(palette.color(QPalette::Base), qcolour(Token::BgInput));
        QCOMPARE(palette.color(QPalette::Text), qcolour(Token::TextPrimary));
        QCOMPARE(palette.color(QPalette::Disabled, QPalette::Text), qcolour(Token::TextDisabled));
    }

    // Every text token reads at 4.5:1 or more on each surface it is set on,
    // and a control's outline at 3:1 against what it sits on. Disabled text
    // is exempt in WCAG, and is not checked.
    void text_tokens_meet_wcag() {
        for (const Token text : {Token::TextPrimary, Token::TextSecondary, Token::TextTertiary}) {
            for (const Token surface : {Token::BgPanel, Token::BgRaised, Token::BgInput}) {
                QVERIFY2(
                    contrast(text, surface) >= kTextContrast,
                    qPrintable(u"text token %1 on surface %2: %3"_s.arg(std::to_underlying(text))
                                   .arg(std::to_underlying(surface))
                                   .arg(contrast(text, surface))));
            }
        }
        for (const Token surface : {Token::BgSelected, Token::BgHover, Token::BgPressed}) {
            QVERIFY(contrast(Token::TextPrimary, surface) >= kTextContrast);
        }
        for (const Token text : {Token::Accent, Token::Danger, Token::Warning}) {
            QVERIFY(contrast(text, Token::BgPanel) >= kTextContrast);
            QVERIFY(contrast(text, Token::BgInput) >= kTextContrast);
        }
        QVERIFY(contrast(Token::TextSecondary, Token::ViewBackground) >= kTextContrast);
        QVERIFY(contrast(Token::BorderControl, Token::BgPanel) >= kOutlineContrast);
        QVERIFY(contrast(Token::BorderControl, Token::BgInput) >= kOutlineContrast);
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

int run_theme_tests(int argc, char** argv) {
    ThemeTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "theme_test.moc"
