// SPDX-License-Identifier: GPL-3.0-or-later
// Whether the interface has room for its texts in every language: a window
// 1280 pixels wide, the narrowest it is laid out for, and nothing cut in it.
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QLabel>
#include <QObject>
#include <QPoint>
#include <QRect>
#include <QScreen>
#include <QSettings>
#include <QSize>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QStyle>
#include <QTabBar>
#include <QTest>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWidget>
#include <QtLogging>

#include <kddockwidgets/core/TitleBar.h>
#include <kddockwidgets/qtwidgets/views/TitleBar.h>

#include <algorithm>
#include <memory>
#include <utility>

#include "lilivy/core/layer.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/ui/command_catalogue.hpp"
#include "lilivy/ui/command_form.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/language.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/osnap.hpp"
#include "lilivy/ui/properties_panel.hpp"
#include "lilivy/ui/render_panel.hpp"
#include "lilivy/ui/title_bar.hpp"
#include "lilivy/ui/tool_panel.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"
#include "window_steps.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

constexpr QSize kWindow{1280, 800};

QApplication& application() {
    auto* const app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (app == nullptr) {
        qFatal("The tests run in a QApplication");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return *app;
}

/// The text `widget` shows, if it is one that shows text.
QString text_of(const QWidget& widget) {
    if (const auto* label = qobject_cast<const QLabel*>(&widget)) {
        return label->text();
    }
    if (const auto* button = qobject_cast<const QAbstractButton*>(&widget)) {
        return button->text();
    }
    if (const auto* box = qobject_cast<const QComboBox*>(&widget)) {
        return box->currentText();
    }
    return {};
}

/// Whether `widget` is narrower than its text asks for; or, for one broken
/// into lines, narrower than the longest of them or lower than them all.
bool too_small(const QWidget& widget) {
    if (const auto* label = qobject_cast<const QLabel*>(&widget); label && label->wordWrap()) {
        const QRect room(0, 0, label->contentsRect().width(), kWindow.height());
        const int longest =
            label->fontMetrics().boundingRect(room, Qt::TextWordWrap, label->text()).width();
        return longest > room.width() || label->height() < label->heightForWidth(label->width());
    }
    return widget.width() < widget.sizeHint().width();
}

/// The texts in `area` that do not show whole, one to a line, for want of room
/// of their own or because they run past its sides. None at all is one too.
QString cut_in(const QWidget& area) {
    QStringList cut;
    int seen = 0;
    for (const QWidget* widget : area.findChildren<QWidget*>()) {
        const QString text = text_of(*widget);
        if (text.isEmpty() || !widget->isVisibleTo(&area)) {
            continue;
        }
        ++seen;
        const int left = widget->mapTo(&area, QPoint()).x();
        if (too_small(*widget) || left < 0 || left + widget->width() > area.width()) {
            cut << u"\"%1\" has %2 px and asks for %3"_s.arg(
                text, QString::number(widget->width()),
                QString::number(widget->sizeHint().width()));
        }
    }
    return seen == 0 ? u"no text"_s : cut.join(u'\n');
}

/// The titles of the docks shown in `window` that do not fit beside the dock's
/// buttons, one to a line. None at all is one too.
QString cut_titles(const QWidget& window) {
    using KDDockWidgets::QtWidgets::TitleBar;
    QStringList cut;
    int seen = 0;
    for (const auto* const bar : window.findChildren<TitleBar*>()) {
        if (!bar->QWidget::isVisible()) {
            continue;
        }
        ++seen;
        int room = bar->QWidget::width();
        for (const auto* const button : bar->findChildren<QAbstractButton*>()) {
            room = button->isVisible() ? std::min(room, button->x()) : room;
        }
        room -= 2 * bar->style()->pixelMetric(QStyle::PM_DockWidgetTitleMargin, nullptr, bar);
        const QString title = bar->titleBar()->title();
        const int asked = bar->fontMetrics().horizontalAdvance(title);
        if (title.isEmpty() || asked > room) {
            cut << u"\"%1\" has %2 px and asks for %3"_s.arg(title, QString::number(room),
                                                             QString::number(asked));
        }
    }
    return seen == 0 ? u"no title"_s : cut.join(u'\n');
}

/// Lets what was changed be laid out, so that a size read next is the new one.
void lay_out() { QTest::qWait(50); }

/// The one `Widget` in `window`.
template <typename Widget>
Widget& only(const QWidget& window) {
    const auto found = window.findChildren<Widget*>();
    if (found.size() != 1) {
        qFatal("The window has not one %s", Widget::staticMetaObject.className());
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return *found.front();
}

/// The page of the ribbon that shows.
const QToolBar* shown_page(const QTabBar& tabs) {
    const auto pages = tabs.parentWidget()->findChildren<QToolBar*>();
    const auto shown = std::ranges::find_if(pages, &QWidget::isVisible);
    return shown == pages.end() ? nullptr : *shown;
}

class LanguageFitTest final : public QObject {
    Q_OBJECT

private:
    static void every_language() {
        QTest::addColumn<QString>("key");
        for (const Language language : kLanguages) {
            const QString key = language_key(language);
            QTest::newRow(qPrintable(key)) << key;
        }
    }

    /// In the row's language from here on.
    static void use_language() {
        QFETCH(QString, key);
        install_language(application(), *std::ranges::find(kLanguages, key, language_key));
    }

    /// Whether the screen can hold a window as wide as the texts are to fit in;
    /// that of GitHub's Windows runners, 1024 x 768, cannot.
    static bool has_room() {
        return QApplication::primaryScreen()->availableSize().width() >= kWindow.width();
    }

    static bool open(MainWindow& window) {
        window.resize(kWindow);
        window.show();
        return QTest::qWaitForWindowExposed(&window) && window.width() == kWindow.width();
    }

private Q_SLOTS:
    void init() {
        if (!has_room()) {
            QSKIP("The screen cannot hold the window the texts are to fit in");
        }
    }
    void cleanup() {
        QSettings{}.clear();
        install_language(application(), Language::English);
    }

    // Every page of the ribbon shows its last button, not an arrow to the
    // rest, and the bar over them its last tab.
    void the_ribbon_fits_data() { every_language(); }
    void the_ribbon_fits() {
        use_language();
        DocumentController document;
        MainWindow window(document);
        QVERIFY(open(window));
        auto* const tabs = window.findChild<QTabBar*>(u"ribbon_tabs"_s);
        QVERIFY(tabs != nullptr);
        QCOMPARE(tabs->count(), 9);
        for (int index = 0; index < tabs->count(); ++index) {
            const QString title = tabs->tabText(index);
            tabs->setCurrentIndex(index);
            QCoreApplication::processEvents();
            QVERIFY2(tabs->rect().contains(tabs->tabRect(index)), qPrintable(title));
            const QToolBar* const page = shown_page(*tabs);
            QVERIFY(page != nullptr);
            const auto* const rest = page->findChild<QToolButton*>(u"qt_toolbar_ext_button"_s);
            QVERIFY(rest != nullptr);
            QVERIFY2(!rest->isVisible(), qPrintable(title));
            QCOMPARE(cut_in(*page), QString{});
        }
    }

    // The bars over and under the views: the design's name beside the menus,
    // the snaps, and what the status bar switches and says.
    void the_bars_fit_data() { every_language(); }
    void the_bars_fit() {
        use_language();
        DocumentController document;
        MainWindow window(document);
        QVERIFY(open(window));
        const QString name = u"Solitaire with a halo, for Ana, second version"_s;
        window.setWindowTitle(name);
        QCOMPARE(only<TitleBar>(window).shown_title(), name);
        QCOMPARE(cut_in(only<OsnapBar>(window)), QString{});
        QCOMPARE(cut_in(*window.statusBar()), QString{});
        const auto* const layer = window.findChild<QLabel*>(u"status_layer"_s);
        QVERIFY(layer != nullptr);
        QCOMPARE(layer->text().toStdString(), document.document().layers().layers().front().name);
    }

    // As the docks are laid out at first, with the Render dock closed.
    void the_docks_titles_fit_data() { every_language(); }
    void the_docks_titles_fit() {
        use_language();
        DocumentController document;
        MainWindow window(document);
        QVERIFY(open(window));
        QCOMPARE(cut_titles(window), QString{});
    }

    // With nothing selected, then a gem, whose rows are the longest; and
    // these take no room from the views.
    void properties_fit_data() { every_language(); }
    void properties_fit() {
        use_language();
        DocumentController document;
        MainWindow window(document);
        QVERIFY(open(window));
        const auto& properties = only<PropertiesPanel>(window);
        QCOMPARE(cut_in(properties), QString{});
        const int views = window.viewports().width();
        const auto& panel = only<CommandPanel>(window);
        for (const QString& line : {u"gem round 2"_s, u"0,0,0"_s, QString{}, u"select all"_s}) {
            type_line(panel, line);
        }
        QVERIFY(!properties_text(window, u"properties_proportions"_s).isEmpty());
        lay_out();
        QTRY_COMPARE(cut_in(properties), QString{});
        QCOMPARE(window.viewports().width(), views);
    }

    // Nor does a name as a file may have it: as long as one can be, in words or
    // in one; and the panel takes less than half the height of the window.
    void a_long_name_fits_data() {
        QTest::addColumn<QString>("name");
        QTest::newRow("words") << u"Ana's solitaire "_s.repeated(60);
        QTest::newRow("parts") << u"solitaire_ring_shank_final_version_for_ana_2026"_s;
        QTest::newRow("one word") << QString(1000, u'M');
    }
    void a_long_name_fits() {
        QFETCH(QString, name);
        DocumentController document;
        MainWindow window(document);
        QVERIFY(open(window));
        // As it opened: on Windows a window can open higher than asked (#218).
        const QSize whole = window.size();
        const QSize views = window.viewports().size();
        const auto& properties = only<PropertiesPanel>(window);
        const core::Millimetres side{1.0};
        const auto shape = geometry::make_box(side, side, side);
        QVERIFY(shape.has_value());
        auto edit = geometry::Edit::add_object(name.toStdString(), core::LayerTable::kDefaultLayer,
                                               *shape, kDisplayDeflection);
        QVERIFY(edit.has_value());
        QVERIFY(document.push(*std::move(edit)));
        document.select_all();
        lay_out();
        QTRY_COMPARE(cut_in(properties), QString{});
        QCOMPARE(window.viewports().size(), views);
        QCOMPARE(window.size(), whole);
        QVERIFY(properties.minimumHeight() < kWindow.height() / 2);
        const auto* const heading = window.findChild<QLabel*>(u"properties_heading"_s);
        QVERIFY(heading != nullptr);
        QVERIFY(heading->toolTip().contains(name.toHtmlEscaped()));
    }

    // Every form a button opens, all of it shown, takes no more room than the
    // properties did.
    void the_forms_fit_data() { every_language(); }
    void the_forms_fit() {
        use_language();
        DocumentController document;
        MainWindow window(document);
        QVERIFY(open(window));
        // As it opened: on Windows a window can open higher than asked (#218).
        const QSize whole = window.size();
        const QSize views = window.viewports().size();
        const auto& tool = only<ToolPanel>(window);
        for (const CommandForm& form : command_forms()) {
            window.findChild<QAction*>(action_name(form.command))->trigger();
            for (auto* const tick : tool.findChildren<QCheckBox*>()) {
                tick->setChecked(true);
            }
            // The longest a scale is called, and a refusal under it all.
            for (auto* const list : tool.findChildren<QComboBox*>()) {
                list->setCurrentIndex(1);
            }
            lay_out();
            QTRY_COMPARE(cut_in(*tool.widget()), QString{});
            QTRY_VERIFY(tool.widget()->width() <= tool.viewport()->width());
            QCOMPARE(window.viewports().size(), views);
            QCOMPARE(window.size(), whole);
        }
    }

    void the_render_dock_fits_data() { every_language(); }
    void the_render_dock_fits() {
        use_language();
        DocumentController document;
        MainWindow window(document);
        QVERIFY(open(window));
        window.findChild<QAction*>(u"show_render"_s)->trigger();
        window.findChild<QToolButton*>(u"batch_header"_s)->setChecked(true);
        const auto& panel = only<RenderPanel>(window);
        auto* const kind = window.findChild<QComboBox*>(u"batch_kind"_s);
        QVERIFY(kind != nullptr);
        for (int index = 0; index < kind->count(); ++index) {
            kind->setCurrentIndex(index);
            QTRY_COMPARE(cut_in(*panel.widget()), QString{});
            QTRY_VERIFY(panel.widget()->width() <= panel.viewport()->width());
            QCOMPARE(window.width(), kWindow.width());
        }
        // And it cannot be made narrower than that.
        QVERIFY(panel.minimumSizeHint().width() > panel.widget()->minimumSizeHint().width());
    }

    // At its narrowest it widens when a part opens that is wider than the rest.
    void the_render_dock_widens_with_what_it_holds() {
        DocumentController document;
        MainWindow window(document);
        QVERIFY(open(window));
        window.findChild<QAction*>(u"show_render"_s)->trigger();
        const auto& panel = only<RenderPanel>(window);
        QWidget* const row = window.findChild<QToolButton*>(u"batch_header"_s);
        const int least = panel.minimumSizeHint().width();
        row->setMinimumWidth(panel.width() + 100);
        QTRY_VERIFY(panel.widget()->width() <= panel.viewport()->width());
        QVERIFY(panel.minimumSizeHint().width() > least);
        QVERIFY(row->width() <= panel.viewport()->width());
    }

    void the_print_dialog_fits_data() { every_language(); }
    void the_print_dialog_fits() {
        use_language();
        DocumentController document;
        MainWindow window(document);
        QVERIFY(open(window));
        type_line(only<CommandPanel>(window), u"box 1 2 3"_s);
        QString cut = u"not asked"_s;
        QTimer timer;
        connect(&timer, &QTimer::timeout, &timer, [&cut] {
            auto* const dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (dialog != nullptr && dialog->objectName() == u"print_options"_s) {
                cut = cut_in(*dialog);
                dialog->reject();
            }
        });
        timer.start(10);
        window.findChild<QAction*>(u"export_for_printing"_s)->trigger();
        QCOMPARE(cut, QString{});
    }
};

}  // namespace

std::unique_ptr<QObject> make_language_fit_tests() { return std::make_unique<LanguageFitTest>(); }

}  // namespace lilivy::ui::test

#include "language_fit_test.moc"
