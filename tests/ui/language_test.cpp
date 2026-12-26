// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/language.hpp"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QByteArray>
#include <QCoreApplication>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFile>
#include <QIODevice>
#include <QList>
#include <QLocale>
#include <QMenu>
#include <QObject>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QTimer>
#include <QTranslator>
#include <QValidator>
#include <QXmlStreamReader>
#include <QtLogging>

#include <memory>
#include <utility>
#include <vector>

#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/main_window.hpp"
#include "suites.hpp"
#include "window_steps.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

QApplication& application() {
    auto* const app = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (app == nullptr) {
        qFatal("The tests run in a QApplication");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return *app;
}

/// A `.ts` file with `contexts` in it.
QByteArray ts_file(const QByteArray& contexts) {
    return R"(<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="es" sourcelanguage="en">
)" + contexts +
           "</TS>\n";
}

/// Every message of the file `path`, as the file has it: the English text,
/// and its translation with the state the file gives it.
struct Written {
    QString context;
    QString source;
    QString translation;
    QString state;
};
std::vector<Written> written_in(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qFatal("There is no %ls", qUtf16Printable(path));
    }
    QXmlStreamReader xml(&file);
    std::vector<Written> messages;
    QString context;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement) {
            continue;
        }
        if (xml.name() == "name"_L1) {
            context = xml.readElementText();
        } else if (xml.name() == "source"_L1) {
            messages.push_back({.context = context,
                                .source = xml.readElementText(),
                                .translation = {},
                                .state = {}});
        } else if (xml.name() == "translation"_L1) {
            messages.back().state = xml.attributes().value("type"_L1).toString();
            messages.back().translation = xml.readElementText();
        }
    }
    if (xml.hasError()) {
        qFatal("%ls is broken: %ls", qUtf16Printable(path), qUtf16Printable(xml.errorString()));
    }
    return messages;
}

/// The places for values (`%1`) in `text`, sorted.
QStringList places(const QString& text) {
    static const QRegularExpression place(u"%L?\\d+|%n"_s);
    QStringList found;
    for (const QRegularExpressionMatch& match : place.globalMatch(text)) {
        found << match.captured();
    }
    found.sort();
    return found;
}

/// The letter `text` takes with Alt, in lower case, or none.
QString mnemonic(const QString& text) {
    static const QRegularExpression marked(u"&([^&])"_s);
    return marked.match(text).captured(1).toLower();
}

/// The whole of the Command panel's log.
QString log_text(const CommandPanel& panel) {
    const auto* log = panel.findChild<QPlainTextEdit*>(u"command_log"_s);
    return log == nullptr ? QString{} : log->toPlainText();
}

/// Put under a translation, keeps what that did not have.
class Misses final : public QTranslator {
    Q_OBJECT

public:
    Misses() { QCoreApplication::installTranslator(this); }
    ~Misses() override = default;
    Misses(const Misses&) = delete;
    Misses& operator=(const Misses&) = delete;
    Misses(Misses&&) = delete;
    Misses& operator=(Misses&&) = delete;

    [[nodiscard]] QString translate(const char* context, const char* source, const char* comment,
                                    int /*n*/) const override {
        texts_.insert(u"%1: %2 (%3)"_s.arg(QString::fromUtf8(context), QString::fromUtf8(source),
                                           QString::fromUtf8(comment)));
        return {};
    }
    [[nodiscard]] bool isEmpty() const override { return false; }

    /// What was missed, but for what is the same in every language.
    [[nodiscard]] QStringList texts() const {
        QStringList missed(texts_.begin(), texts_.end());
        missed.removeIf([](const QString& text) {
            return text.startsWith("QGuiApplication: QT_LAYOUT_DIRECTION"_L1) ||
                   text.startsWith("QProgressBar: %p%"_L1) || text == "QWidget: * ()"_L1 ||
                   text.startsWith("QShortcut: "_L1);
        });
        missed.sort();
        return missed;
    }

private:
    mutable QSet<QString> texts_;
};

/// Adds `text` to `translator` as a file; what `add` says.
bool add(TsTranslator& translator, const QByteArray& text) {
    QBuffer file;
    file.setData(text);
    return file.open(QIODevice::ReadOnly) && translator.add(file);
}

class LanguageTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // The other tests expect English, and no setting.
    void cleanup() {
        QSettings{}.clear();
        install_language(application(), Language::English);
    }

    void a_message_is_found_by_its_context_and_comment() {
        TsTranslator translator;
        QVERIFY(translator.isEmpty());
        QVERIFY(add(translator, ts_file(R"(
<context>
    <name>One</name>
    <message>
        <source>Point</source>
        <translation>Punto</translation>
    </message>
    <message>
        <source>Point</source>
        <comment>of a knife</comment>
        <extracomment>Told to the translator.</extracomment>
        <translation>Punta</translation>
    </message>
</context>
<context>
    <name>Two</name>
    <message>
        <source>Point</source>
        <translation>Apuntar</translation>
    </message>
    <message>
        <source>&lt;b&gt;%1&lt;/b&gt; &amp; more…</source>
        <translation>&lt;b&gt;%1&lt;/b&gt; y más…</translation>
    </message>
</context>
)")));
        QVERIFY(!translator.isEmpty());
        QCOMPARE(translator.translate("One", "Point", nullptr, -1), u"Punto"_s);
        QCOMPARE(translator.translate("One", "Point", "", -1), u"Punto"_s);
        QCOMPARE(translator.translate("One", "Point", "of a knife", -1), u"Punta"_s);
        QCOMPARE(translator.translate("Two", "Point", nullptr, -1), u"Apuntar"_s);
        QCOMPARE(translator.translate("Two", "<b>%1</b> & more…", nullptr, -1),
                 u"<b>%1</b> y más…"_s);
        // Neither the context nor the comment is guessed.
        QVERIFY(translator.translate("Three", "Point", nullptr, -1).isNull());
        QVERIFY(translator.translate("Two", "Point", "of a knife", -1).isNull());
    }

    // Null, and not empty text, is what makes Qt show the English.
    void a_message_not_translated_is_null() {
        TsTranslator translator;
        QVERIFY(add(translator, ts_file(R"(
<context>
    <name>One</name>
    <message>
        <source>Unfinished</source>
        <translation type="unfinished">A medias</translation>
    </message>
    <message>
        <source>Vanished</source>
        <translation type="vanished">Ida</translation>
    </message>
    <message>
        <source>Empty</source>
        <translation></translation>
    </message>
    <message numerus="yes">
        <source>%n stone(s)</source>
        <translation>
            <numerusform>%n piedra</numerusform>
            <numerusform>%n piedras</numerusform>
        </translation>
    </message>
    <message>
        <source>Done</source>
        <translation>Listo</translation>
    </message>
</context>
)")));
        for (const char* source : {"Unfinished", "Vanished", "Empty", "%n stone(s)", "Absent"}) {
            QVERIFY2(translator.translate("One", source, nullptr, -1).isNull(), source);
        }
        QCOMPARE(translator.translate("One", "Done", nullptr, -1), u"Listo"_s);
    }

    void a_later_file_adds_to_the_former() {
        TsTranslator translator;
        const auto file = [](const QByteArray& source, const QByteArray& translation) {
            return ts_file("<context><name>One</name><message><source>" + source +
                           "</source><translation>" + translation +
                           "</translation></message></context>");
        };
        QVERIFY(add(translator, file("Box", "Caja")));
        QVERIFY(add(translator, file("Cone", "Cono")));
        QCOMPARE(translator.translate("One", "Box", nullptr, -1), u"Caja"_s);
        QCOMPARE(translator.translate("One", "Cone", nullptr, -1), u"Cono"_s);
    }

    void a_broken_file_adds_nothing() {
        const QByteArray whole = ts_file(
            "<context><name>One</name><message><source>Box</source>"
            "<translation>Caja</translation></message></context>");
        TsTranslator translator;
        QVERIFY(!add(translator, {}));
        QVERIFY(!add(translator, "Not XML"));
        QVERIFY(!add(translator, "<html/>"));
        // Cut off after a message that was whole.
        QVERIFY(!add(translator, whole.first(whole.indexOf("</context>"))));
        QVERIFY(translator.isEmpty());
        QVERIFY(translator.translate("One", "Box", nullptr, -1).isNull());
        QVERIFY(add(translator, whole));
        QCOMPARE(translator.translate("One", "Box", nullptr, -1), u"Caja"_s);
    }

    void keys_and_titles_are_the_contracts() {
        QStringList keys;
        QStringList titles;
        for (const Language language : kLanguages) {
            keys << language_key(language);
            titles << language_title(language);
        }
        QCOMPARE(keys, QStringList({u"en"_s, u"es"_s, u"pt_BR"_s, u"pt_PT"_s, u"fr"_s}));
        QCOMPARE(titles, QStringList({u"English"_s, u"Español"_s, u"Português (Brasil)"_s,
                                      u"Português (Portugal)"_s, u"Français"_s}));
    }

    void the_systems_languages_choose_ours_data() {
        QTest::addColumn<QStringList>("wanted");
        QTest::addColumn<QString>("key");
        QTest::newRow("Argentina") << QStringList{u"es-AR"_s} << u"es"_s;
        QTest::newRow("Latin America") << QStringList{u"es-419"_s} << u"es"_s;
        QTest::newRow("with a script") << QStringList{u"es-Latn-AR"_s} << u"es"_s;
        QTest::newRow("POSIX spelling") << QStringList{u"pt_PT"_s} << u"pt_PT"_s;
        QTest::newRow("Portuguese") << QStringList{u"pt"_s} << u"pt_BR"_s;
        QTest::newRow("Brazil") << QStringList{u"pt-BR"_s} << u"pt_BR"_s;
        QTest::newRow("Brazil with a script") << QStringList{u"pt-Latn-BR"_s} << u"pt_BR"_s;
        QTest::newRow("Portugal") << QStringList{u"pt-PT"_s, u"pt"_s} << u"pt_PT"_s;
        QTest::newRow("Angola") << QStringList{u"pt-AO"_s} << u"pt_PT"_s;
        QTest::newRow("Canada") << QStringList{u"fr-CA"_s} << u"fr"_s;
        QTest::newRow("German") << QStringList{u"de"_s} << u"en"_s;
        QTest::newRow("German, then French") << QStringList{u"de"_s, u"fr-CH"_s} << u"fr"_s;
        QTest::newRow("English, then Spanish") << QStringList{u"en-GB"_s, u"es"_s} << u"en"_s;
        QTest::newRow("none") << QStringList{} << u"en"_s;
        QTest::newRow("an empty one") << QStringList{QString{}} << u"en"_s;
    }
    void the_systems_languages_choose_ours() {
        QFETCH(QStringList, wanted);
        QFETCH(QString, key);
        QCOMPARE(language_key(language_for(wanted)), key);
    }

    // As the command line takes them, where a comma parts coordinates.
    void numbers_have_a_decimal_point_and_no_grouping() {
        QLocale::setDefault(QLocale(QLocale::Spanish, QLocale::Spain));
        QCOMPARE(QLocale().toString(0.15), u"0,15"_s);  // Or the test shows nothing.
        install_language(application(), Language::English);
        QCOMPARE(QLocale().toString(0.15), u"0.15"_s);
        QCOMPARE(QLocale().toString(12345.5, 'f', 1), u"12345.5"_s);
        const QDoubleSpinBox box;
        QCOMPARE(box.textFromValue(0.15), u"0.15"_s);
        QString typed = u"0.15"_s;
        int position = 0;
        QCOMPARE(box.validate(typed, position), QValidator::Acceptable);
        QCOMPARE(box.valueFromText(typed), 0.15);
    }

    // The keypads of many keyboards type a comma, and 15 % for 1,5 % would
    // spoil a cast.
    void a_comma_typed_is_a_decimal_point_data() {
        QTest::addColumn<QString>("typed");
        QTest::newRow("comma") << u"1,5"_s;
        QTest::newRow("point") << u"1.5"_s;
    }
    void a_comma_typed_is_a_decimal_point() {
        QFETCH(QString, typed);
        DocumentController document;
        const MainWindow window(document);
        double value = 0.0;
        QString shown;
        QTimer type;
        QObject::connect(&type, &QTimer::timeout, &type, [&] {
            auto* const dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (dialog == nullptr) {
                return;
            }
            type.stop();
            if (auto* const box = dialog->findChild<QDoubleSpinBox*>(u"print_shrinkage"_s)) {
                box->selectAll();
                QTest::keyClicks(box, typed);
                value = box->value();
                shown = box->cleanText();
            }
            dialog->reject();
        });
        type.start(0);
        window.findChild<QAction*>(u"export_for_printing"_s)->trigger();
        QCOMPARE(value, 1.5);
        QCOMPARE(shown, u"1.5"_s);
    }

    void the_setting_comes_before_the_systems_language() {
        const QStringList german{u"de-DE"_s};
        QCOMPARE(kept_language(german), Language::English);
        // One the program has no files of is as if there were none.
        QSettings{}.setValue(kLanguageSetting, u"tlh"_s);
        QCOMPARE(kept_language(german), Language::English);
        // The system's language, and the setting before it.
        const QStringList argentina{u"es-AR"_s};
        QCOMPARE(kept_language(argentina), Language::Spanish);
        QSettings{}.setValue(kLanguageSetting, u"en"_s);
        QCOMPARE(kept_language(argentina), Language::English);
        QSettings{}.setValue(kLanguageSetting, u"es"_s);
        QCOMPARE(kept_language(german), Language::Spanish);
    }

    // One of ours that the program does not have yet is passed over, not
    // taken for English: the person may read the next one.
    void a_language_not_there_leaves_the_next_one() {
        for (const Language language : kLanguages) {
            if (!has_language(language)) {
                QCOMPARE(kept_language({language_key(language), u"es-AR"_s}), Language::Spanish);
                QCOMPARE(kept_language({language_key(language)}), Language::English);
            }
        }
        QCOMPARE(kept_language({u"de"_s, u"en-GB"_s, u"es"_s}), Language::English);
    }

    void every_translation_is_whole_data() {
        QTest::addColumn<QString>("path");
        for (const Language language : kLanguages) {
            if (language == Language::English || !has_language(language)) {
                continue;
            }
            for (const QString& file : {u"lilivy"_s, u"qt"_s}) {
                const QString name = u"%1_%2.ts"_s.arg(file, language_key(language));
                QTest::newRow(qPrintable(name)) << u":/lilivy/translations/"_s + name;
            }
        }
    }
    void every_translation_is_whole() {
        QFETCH(QString, path);
        const std::vector<Written> messages = written_in(path);
        QVERIFY(messages.size() > 50);
        const auto spaced = [](const QString& text) {
            return std::pair(text.startsWith(u' '), text.endsWith(u' '));
        };
        for (const Written& message : messages) {
            const QString what = message.context + u": "_s + message.source;
            QVERIFY2(message.state.isEmpty() && !message.translation.isEmpty(), qPrintable(what));
            QVERIFY2(places(message.translation) == places(message.source), qPrintable(what));
            QVERIFY2(spaced(message.translation) == spaced(message.source), qPrintable(what));
        }
    }

    void a_window_is_all_in_the_language() {
        const Misses misses;
        install_language(application(), Language::Spanish);
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        // What is made only once it is shown.
        window.findChild<QAction*>(u"show_render"_s)->trigger();
        const auto* const panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        for (const QString& line :
             {u"box 4 5 6"_s, u"select all"_s, u"metal 18k-yellow"_s, u"box 1"_s, u"cylinder"_s}) {
            type_line(*panel, line);
        }
        QCOMPARE(window.findChild<QMenu*>(u"file"_s)->title(), u"&Archivo"_s);
        QVERIFY(log_text(*panel).contains(u"Se agregó una caja de 4 × 5 × 6 mm"_s));
        QCOMPARE(document.document().model().objects().front().name, "Caja");
        QCOMPARE(misses.texts().join(u'\n'), QString{});
    }

    void no_two_entries_of_a_menu_take_the_same_letter() {
        install_language(application(), Language::Spanish);
        DocumentController document;
        const MainWindow window(document);
        const auto taken_twice = [](const QList<QAction*>& actions) {
            QStringList letters;
            for (const QAction* action : actions) {
                if (const QString letter = mnemonic(action->text()); !letter.isEmpty()) {
                    letters << letter;
                }
            }
            return letters.removeDuplicates() > 0;
        };
        const QStringList menus{u"file"_s, u"edit"_s, u"view"_s};
        for (const QString& name : menus) {
            const auto* const menu = window.findChild<QMenu*>(name);
            QVERIFY2(menu != nullptr, qPrintable(name));
            QVERIFY2(!taken_twice(menu->actions()), qPrintable(name));
        }
    }
};

}  // namespace

std::unique_ptr<QObject> make_language_tests() { return std::make_unique<LanguageTest>(); }

}  // namespace lilivy::ui::test

#include "language_test.moc"
