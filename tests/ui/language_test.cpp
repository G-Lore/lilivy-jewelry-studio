// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/language.hpp"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QByteArray>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QIODevice>
#include <QList>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QObject>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTranslator>
#include <QValidator>
#include <QXmlStreamReader>
#include <QtLogging>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "lilivy/core/layer.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/native.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/file_path.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/interchange.hpp"
#include "lilivy/ui/layer_colours.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/standard_layers.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"
#include "wait_for_job.hpp"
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

/// Whether the file `path` now holds `bytes` and nothing else.
bool write_bytes(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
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

/// Whether two of `texts` take the same letter with Alt.
bool share_a_letter(const QStringList& texts) {
    QStringList letters;
    for (const QString& text : texts) {
        if (const QString letter = mnemonic(text); !letter.isEmpty()) {
            letters << letter;
        }
    }
    return letters.removeDuplicates() > 0;
}

/// The whole of the Command panel's log.
QString log_text(const CommandPanel& panel) {
    const auto* log = panel.findChild<QPlainTextEdit*>(u"command_log"_s);
    return log == nullptr ? QString{} : log->toPlainText();
}

/// Answers, one after another, the questions a window asks: each step has a
/// question's object name and what to press in it.
class Answers final {
public:
    struct Step {
        QString question;
        std::function<QAbstractButton*(QMessageBox&)> button;
    };
    explicit Answers(std::vector<Step> steps) : steps_{std::move(steps)} {
        QObject::connect(&timer_, &QTimer::timeout, &timer_, [this] {
            auto* const question = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (question == nullptr || answered_ == steps_.size() ||
                question->objectName() != steps_.at(answered_).question) {
                return;
            }
            // Counted first: pressing the button may ask the next one.
            const Step& step = steps_.at(answered_++);
            step.button(*question)->click();
        });
        timer_.start(kMilliseconds);
    }

    /// Whether every question was asked, in order.
    [[nodiscard]] bool all_asked() const noexcept { return answered_ == steps_.size(); }

private:
    static constexpr int kMilliseconds = 10;
    QTimer timer_;
    std::vector<Step> steps_;
    std::size_t answered_ = 0;
};

/// The answer to the restart question: now, or later.
Answers::Step restart(bool now) {
    return {.question = u"restart_for_language"_s, .button = [now](QMessageBox& question) {
                const auto buttons = question.buttons();
                return *std::ranges::find(
                    buttons, now ? QMessageBox::AcceptRole : QMessageBox::RejectRole,
                    [&question](QAbstractButton* button) { return question.buttonRole(button); });
            }};
}

/// An answer to the question about unsaved changes.
Answers::Step unsaved(QMessageBox::StandardButton answer) {
    return {.question = u"unsaved_changes"_s,
            .button = [answer](QMessageBox& question) { return question.button(answer); }};
}

/// Changes the design, so that closing it asks.
void change(const DocumentController& document, const CommandPanel& panel) {
    type_line(panel, u"box 1 2 3"_s);
    if (document.document().is_clean()) {
        qFatal("The design did not change");
    }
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

private:
    static void every_language() {
        QTest::addColumn<QString>("key");
        for (const Language language : kLanguages) {
            const QString key = language_key(language);
            QTest::newRow(qPrintable(key)) << key;
        }
    }

private Q_SLOTS:
    // The other tests expect English, and no setting.
    void cleanup() {
        QSettings{}.clear();
        install_language(application(), Language::English);
    }

    void a_message_is_found_by_its_context_and_comment() {
        TsTranslator translator(Language::Spanish);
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
        TsTranslator translator(Language::Spanish);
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
        TsTranslator translator(Language::Spanish);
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
        TsTranslator translator(Language::Spanish);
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
        QCOMPARE(kept_language({u"de"_s, u"fr-CA"_s, u"es"_s}), Language::French);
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

    void a_window_is_all_in_the_language_data() {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("added");
        QTest::addColumn<QString>("name");
        QTest::newRow("Spanish") << u"es"_s << u"&Archivo"_s
                                 << u"Se agregó una caja de 4 × 5 × 6 mm"_s << u"Caja"_s;
        QTest::newRow("Brazil") << u"pt_BR"_s << u"&Arquivo"_s
                                << u"Caixa de 4 × 5 × 6 mm adicionada"_s << u"Caixa"_s;
        QTest::newRow("Portugal") << u"pt_PT"_s << u"&Ficheiro"_s
                                  << u"Foi adicionada uma caixa de 4 × 5 × 6 mm"_s << u"Caixa"_s;
        QTest::newRow("French") << u"fr"_s << u"&Fichier"_s << u"Boîte de 4 × 5 × 6 mm ajoutée"_s
                                << u"Boîte"_s;
    }
    void a_window_is_all_in_the_language() {
        QFETCH(QString, key);
        QFETCH(QString, file);
        QFETCH(QString, added);
        QFETCH(QString, name);
        const Misses misses;
        // As the program starts in the language kept (src/app/main.cpp).
        QSettings{}.setValue(kLanguageSetting, key);
        install_language(application(), kept_language({u"de"_s}));
        QCOMPARE(language_key(current_language()), key);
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
        QCOMPARE(window.findChild<QMenu*>(u"file"_s)->title(), file);
        QVERIFY(log_text(*panel).contains(added));
        QCOMPARE(QString::fromStdString(document.document().model().objects().front().name), name);
        QCOMPARE(misses.texts().join(u'\n'), QString{});
    }

    // A layer with no Qt words its errors in English and marks them; `ui`
    // looks each text up, those that are values of another too.
    void a_message_is_translated_with_the_messages_in_it() {
        const core::Message message{
            core::marked("Message", "%1 is not a usable length: '%2'"),
            core::Message{core::marked("Message", "A coordinate of <%1>"), "centre"}, "1e999"};
        QCOMPARE(translated(message),
                 u"A coordinate of <centre> is not a usable length: '1e999'"_s);
        install_language(application(), Language::Spanish);
        QCOMPARE(translated(message),
                 u"Una coordenada de <centre> no es una longitud válida: “1e999”"_s);
        // One with no translation is in English, as any other text is.
        QCOMPARE(translated(core::Message::verbatim("Type a command")), u"Type a command"_s);
    }

    void a_wrong_command_is_refused_in_the_language() {
        install_language(application(), Language::Spanish);
        DocumentController document;
        const MainWindow window(document);
        const auto* const panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        type_line(*panel, u"esfera"_s);
        QVERIFY2(log_text(*panel).contains(u"Comando desconocido: “esfera”"_s),
                 qPrintable(log_text(*panel)));
        type_line(*panel, u"layer delete"_s);
        QVERIFY2(log_text(*panel).contains(u"“layer” no tiene “delete”: se esperaba "_s),
                 qPrintable(log_text(*panel)));
        QVERIFY(log_text(*panel).contains(u" o "_s));
    }

    // What `geometry` refuses at once, and what it refuses in a job.
    void a_geometry_refusal_is_in_the_language() {
        install_language(application(), Language::Spanish);
        DocumentController document;
        const MainWindow window(document);
        const auto* const panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        type_line(*panel, u"sphere 0,0,0 0"_s);
        QVERIFY2(log_text(*panel).contains(u"el radio debe ser de 0.001 mm a 1000 mm, no 0"_s),
                 qPrintable(log_text(*panel)));

        const QSignalSpy failed(&document.jobs(), &GeometryJobs::failed);
        for (const QString& line : {u"box 1 1 1"_s, u"select all"_s, u"move 9,0,0"_s,
                                    u"box 1 1 1"_s, u"select all"_s, u"intersection"_s}) {
            type_line(*panel, line);
        }
        QVERIFY(wait_for_job(document));
        QCOMPARE(failed.count(), 1);
        QCOMPARE(failed.first().first().toString(), u"los sólidos no se superponen"_s);
    }

    // What `render` refuses, the size typed for a picture.
    void a_render_refusal_is_in_the_language() {
        install_language(application(), Language::Spanish);
        StudioSettings settings = default_studio_settings();
        const auto taken = take_word(settings, u"2x2"_s);
        QVERIFY(!taken.has_value());
        QCOMPARE(taken.error(),
                 u"los lados de una imagen deben medir de 4 a 8192 píxeles, no 2 x 2"_s);
    }

    // The reason is in the language; what is wrong inside a damaged file
    // stays in English, for whoever mends it.
    void a_file_refused_is_refused_in_the_language() {
        install_language(application(), Language::Spanish);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString mesh = directory.filePath(u"ring.stl"_s);
        QVERIFY(write_bytes(mesh, "ring"));
        DocumentController document;
        MainWindow window(document);
        const auto refused =
            import_file(document.document().layers(), mesh, geometry::Interrupt::never());
        QVERIFY(!refused.has_value());
        QCOMPARE(refused.error(), u"ring.stl: el archivo no es STL"_s);

        const QString design = directory.filePath(u"ring.lilivy"_s);
        QVERIFY(write_bytes(design, "ring"));
        QVERIFY(window.open_from(design));
        QVERIFY(wait_for_job(document));
        QCOMPARE(window.statusBar()->currentMessage(),
                 u"ring.lilivy: el archivo no es un documento de Lilivy"_s);
        QVERIFY(geometry::save_document(to_path(design), geometry::Document{}).has_value());
        constexpr qint64 kMidHeader = 10;  // Past what names the format: in its version.
        QVERIFY(QFile::resize(design, kMidHeader));
        QVERIFY(window.open_from(design));
        QVERIFY(wait_for_job(document));
        QCOMPARE(window.statusBar()->currentMessage(),
                 u"ring.lilivy: no se puede leer el archivo: the file's header is cut short"_s);
    }

    // A program that cannot be started again says so, in the language, once the
    // window is gone (#208); one that can says nothing.
    void a_restart_that_fails_is_told() {
        const auto restart_to = [](const QString& program) {
            QString told;
            const Answers answers(
                {{.question = u"restart_failed"_s, .button = [&told](QMessageBox& failed) {
                      told = failed.text();
                      return failed.button(QMessageBox::Ok);
                  }}});
            start_again(program, {u"--version"_s});
            return answers.all_asked() ? told : QString{};
        };
        install_language(application(), Language::Spanish);
        const QTemporaryDir folder;
        QTest::ignoreMessage(QtWarningMsg, "Lilivy could not be started again");
        QCOMPARE(restart_to(folder.filePath(u"moved-away"_s)),
                 u"No se ha podido volver a abrir Lilivy."_s);
        // One that says its version and ends, with no window.
        QCOMPARE(restart_to(QStringLiteral(LILIVY_FAKE_BLENDER_PATH)), QString{});
    }

    void what_an_import_leaves_out_is_told_in_the_language() {
        install_language(application(), Language::Spanish);
        const DocumentController document;
        const auto import = import_file(document.document().layers(),
                                        QString::fromUtf8(LILIVY_RHINO_CORPUS_DIR "/leftovers.3dm"),
                                        geometry::Interrupt::never());
        QVERIFY(import.has_value());
        const QString notes = import->notes.join(u'\n');
        QVERIFY2(notes.contains(u"1 punto (no se admite su importación)"_s), qPrintable(notes));
        QVERIFY2(notes.contains(u"bloque “Setting” (1 instancia)"_s), qPrintable(notes));
    }

    void the_menu_has_the_languages_the_program_has() {
        install_language(application(), Language::Spanish);
        DocumentController document;
        const MainWindow window(document);
        const auto* const menu = window.findChild<QMenu*>(u"language"_s);
        QVERIFY(menu != nullptr);
        QStringList names;
        QStringList checked;
        for (const QAction* action : menu->actions()) {
            names << action->text();
            if (action->isChecked()) {
                checked << action->objectName();
            }
        }
        QCOMPARE(names, QStringList({u"English"_s, u"Español"_s, u"Português (Brasil)"_s,
                                     u"Português (Portugal)"_s, u"Français"_s}));
        QCOMPARE(checked, QStringList{u"language_es"_s});
    }

    // Kept at once, whatever the answer; what is shown stays as it is.
    void a_language_chosen_waits_for_the_next_start() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const QSignalSpy asked(&window, &MainWindow::restart_asked);
        const Answers later({restart(false)});
        window.findChild<QAction*>(u"language_es"_s)->trigger();
        QVERIFY(later.all_asked());
        QCOMPARE(QSettings{}.value(kLanguageSetting).toString(), u"es"_s);
        QCOMPARE(current_language(), Language::English);
        QVERIFY(window.isVisible());
        // Back to the one shown: there is nothing to start again for.
        window.findChild<QAction*>(u"language_en"_s)->trigger();
        QCOMPARE(QSettings{}.value(kLanguageSetting).toString(), u"en"_s);
        window.close();
        QCOMPARE(asked.count(), 0);
    }

    void a_restart_opens_the_same_design() {
        const QTemporaryDir directory;
        const QString path = directory.filePath(u"ring.lilivy"_s);
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.save_to(path));
        change(document, *window.findChild<CommandPanel*>());
        const QSignalSpy asked(&window, &MainWindow::restart_asked);
        const Answers answers({restart(true), unsaved(QMessageBox::Save)});
        window.findChild<QAction*>(u"language_es"_s)->trigger();
        QVERIFY(answers.all_asked());
        QVERIFY(!window.isVisible());
        QCOMPARE(asked.count(), 1);
        QCOMPARE(asked.first().first().toString(), path);
        QVERIFY(document.document().is_clean());
    }

    // The window closes, and says so, only once the job has stopped.
    void a_restart_waits_for_a_job_to_stop() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(document.jobs().start(
            u"Endless"_s, {},
            [](std::span<const JobInput> /*inputs*/, const geometry::Interrupt& interrupt)
                -> std::expected<Landing, geometry::GeometryError> {
                while (!interrupt.stopped()) {
                    std::this_thread::yield();
                }
                return std::unexpected(geometry::GeometryError{
                    .kind = geometry::GeometryErrorKind::Cancelled,
                    .message = core::Message::verbatim("the job was cancelled")});
            }));
        const QSignalSpy asked(&window, &MainWindow::restart_asked);
        const Answers answers({restart(true)});
        window.findChild<QAction*>(u"language_es"_s)->trigger();
        QVERIFY(answers.all_asked());
        QCOMPARE(asked.count(), 0);
        QVERIFY(wait_for_job(document));
        QTRY_COMPARE(asked.count(), 1);
        QVERIFY(!window.isVisible());
    }

    // Closing cancels the opening: what starts again opens that design, not the
    // one before it.
    void a_restart_opens_the_design_that_was_opening() {
        const QTemporaryDir directory;
        const QString path = directory.filePath(u"ring.lilivy"_s);
        {
            // Enough of them that the question is answered before they are read.
            constexpr int kBalls = 200;
            const auto ball =
                geometry::make_sphere({.x = 0.0, .y = 0.0, .z = 0.0}, core::Millimetres{5.0});
            QVERIFY(ball.has_value());
            geometry::Document balls;
            for (int index = 0; index < kBalls; ++index) {
                auto add = geometry::Edit::add_object("Ball", core::LayerTable::kDefaultLayer,
                                                      *ball, core::Millimetres{1.0});
                QVERIFY(add.has_value());
                QVERIFY(balls.push(*std::move(add)).has_value());
            }
            QVERIFY(geometry::save_document(to_path(path), balls).has_value());
        }
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const QSignalSpy asked(&window, &MainWindow::restart_asked);
        QVERIFY(window.open_from(path));
        const Answers answers({restart(true)});
        window.findChild<QAction*>(u"language_es"_s)->trigger();
        QVERIFY(answers.all_asked());
        QTRY_COMPARE(asked.count(), 1);
        QCOMPARE(asked.first().first().toString(), path);
    }

    // Nor does closing the window later, for another reason.
    void a_restart_cancelled_restarts_nothing() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        change(document, *window.findChild<CommandPanel*>());
        const QSignalSpy asked(&window, &MainWindow::restart_asked);
        {
            const Answers answers({restart(true), unsaved(QMessageBox::Cancel)});
            window.findChild<QAction*>(u"language_es"_s)->trigger();
            QVERIFY(answers.all_asked());
        }
        QVERIFY(window.isVisible());
        QCOMPARE(asked.count(), 0);
        {
            const Answers answers({unsaved(QMessageBox::Discard)});
            QVERIFY(window.close());
            QVERIFY(answers.all_asked());
        }
        QCOMPARE(asked.count(), 0);
    }

    void the_command_line_names_a_design() {
        QCOMPARE(design_argument({}), std::nullopt);
        QCOMPARE(design_argument({u"lilivy"_s}), std::nullopt);
        QCOMPARE(design_argument({u"lilivy"_s, QString{}}), std::nullopt);
        QCOMPARE(design_argument({u"lilivy"_s, u"rings/a b.lilivy"_s, u"other"_s}),
                 QDir::current().absoluteFilePath(u"rings/a b.lilivy"_s));
        const QString full = QDir::temp().absoluteFilePath(u"ñandú.lilivy"_s);
        QCOMPARE(design_argument({u"lilivy"_s, full}), full);
    }

    void the_english_layers_are_those_the_rest_names() {
        QCOMPARE(standard_layer_name(StandardLayer::Default),
                 core::LayerTable{}.layers().front().name);
        QCOMPARE(standard_layer_name(StandardLayer::Gems), kGemsLayer);
        QCOMPARE(standard_layer_name(StandardLayer::Cutters), kCuttersLayer);
        QCOMPARE(standard_layer_name(StandardLayer::Settings), kSettingsLayer);
    }

    // In every language, whichever is in use; and no name is that of two.
    void a_standard_layer_is_known_by_its_name_in_any_language() {
        std::vector<std::pair<StandardLayer, std::string>> named;
        for (const Language language : kLanguages) {
            if (has_language(language)) {
                install_language(application(), language);
                for (const StandardLayer layer : kStandardLayers) {
                    named.emplace_back(layer, standard_layer_name(layer));
                }
            }
        }
        QCOMPARE(named.size(), kLanguages.size() * kStandardLayers.size());
        for (const Language language : kLanguages) {
            install_language(application(), language);
            for (const auto& [layer, name] : named) {
                QCOMPARE(standard_layer_named(name), layer);
                core::LayerTable table;
                QVERIFY(table.rename(core::LayerTable::kDefaultLayer, "Mine").has_value());
                QCOMPARE(known_layer(table, layer), std::nullopt);
                const auto id = table.add(name, core::LayerTable::kDefaultColour);
                QVERIFY(id.has_value());
                QCOMPARE(known_layer(table, layer), *id);
            }
        }
        QCOMPARE(standard_layer_named("Mine"), std::nullopt);
    }

    void a_new_design_starts_in_the_language() {
        install_language(application(), Language::Spanish);
        DocumentController document;
        MainWindow window(document);
        const auto untouched = [&document] {
            const geometry::Document& design = document.document();
            return design.is_clean() && !design.can_undo() && design.layers().layers().size() == 1;
        };
        QVERIFY(untouched());
        QCOMPARE(document.document().layers().layers().front().name, "Predeterminada");
        // And so does the next, whatever was done to this one.
        QVERIFY(
            document.push(geometry::Edit::rename_layer(core::LayerTable::kDefaultLayer, "Anillo")));
        const Answers answers({unsaved(QMessageBox::Discard)});
        window.findChild<QAction*>(u"new"_s)->trigger();
        QVERIFY(answers.all_asked());
        QVERIFY(untouched());
        QCOMPARE(document.document().layers().layers().front().name, "Predeterminada");
    }

    void a_design_goes_on_in_another_language_data() {
        QTest::addColumn<QString>("first");
        QTest::addColumn<QString>("then");
        QTest::addColumn<QStringList>("layers");
        QTest::newRow("English, then Spanish")
            << u"en"_s << u"es"_s << QStringList{u"Default"_s, u"Gems"_s, u"Cortadores"_s};
        QTest::newRow("Spanish, then English")
            << u"es"_s << u"en"_s << QStringList{u"Predeterminada"_s, u"Gemas"_s, u"Cutters"_s};
        QTest::newRow("French, then Portugal")
            << u"fr"_s << u"pt_PT"_s << QStringList{u"Par défaut"_s, u"Gemmes"_s, u"Cortadores"_s};
        QTest::newRow("Brazil, then French")
            << u"pt_BR"_s << u"fr"_s << QStringList{u"Padrão"_s, u"Gemas"_s, u"Outils de coupe"_s};
    }
    void a_design_goes_on_in_another_language() {
        QFETCH(QString, first);
        QFETCH(QString, then);
        QFETCH(QStringList, layers);
        install_language(application(), *std::ranges::find(kLanguages, first, language_key));
        DocumentController document;
        ViewportGrid grid;
        CommandPanel panel(document, grid);
        const auto add_gem = [&panel](const QString& at) {
            type_line(panel, u"gem round 2"_s);
            type_line(panel, at);
            type_line(panel, QString{});
        };
        add_gem(u"0,0,0"_s);
        install_language(application(), *std::ranges::find(kLanguages, then, language_key));
        add_gem(u"5,0,0"_s);
        type_line(panel, u"select all"_s);
        type_line(panel, u"cutter"_s);
        QVERIFY(wait_for_job(document));
        QStringList names;
        for (const core::Layer& layer : document.document().layers().layers()) {
            names << QString::fromStdString(layer.name);
        }
        QCOMPARE(names, layers);
        const auto objects = document.document().model().objects();
        QCOMPARE(objects.size(), 4U);
        QCOMPARE(objects[1].layer, objects[0].layer);
        QCOMPARE(objects[3].layer, objects[2].layer);
    }

    // A file's "Default" is the layer a new design starts with.
    void an_import_lands_on_the_same_layer_in_another_language() {
        const QTemporaryDir directory;
        const QString path = directory.filePath(u"box.step"_s);
        {
            DocumentController english;
            ViewportGrid grid;
            const CommandPanel panel(english, grid);
            type_line(panel, u"box 1 2 3"_s);
            const std::vector<geometry::ObjectId> ids{
                english.document().model().objects().front().id};
            QVERIFY(export_file(english.document(), ids, path).has_value());
        }
        install_language(application(), Language::Spanish);
        DocumentController spanish;
        auto read = import_file(spanish.document().layers(), path, geometry::Interrupt::never());
        QVERIFY(read.has_value());
        QVERIFY(spanish.push(std::move(read->edit)));
        QCOMPARE(spanish.document().model().objects().size(), 1U);
        QCOMPARE(spanish.document().layers().layers().size(), 1U);
    }

    void no_two_entries_of_a_menu_take_the_same_letter_data() { every_language(); }
    void no_two_entries_of_a_menu_take_the_same_letter() {
        QFETCH(QString, key);
        install_language(application(), *std::ranges::find(kLanguages, key, language_key));
        DocumentController document;
        const MainWindow window(document);
        const auto taken_twice = [](const QList<QAction*>& actions) {
            QStringList texts;
            for (const QAction* action : actions) {
                texts << action->text();
            }
            return share_a_letter(texts);
        };
        const QStringList menus{u"file"_s, u"edit"_s, u"view"_s};
        for (const QString& name : menus) {
            const auto* const menu = window.findChild<QMenu*>(name);
            QVERIFY2(menu != nullptr, qPrintable(name));
            QVERIFY2(!taken_twice(menu->actions()), qPrintable(name));
        }
        const auto* const bar = window.findChild<QMenuBar*>(u"menus"_s);
        QVERIFY(bar != nullptr);
        QVERIFY(!taken_twice(bar->actions()));
    }

    // Nor two of what one of Qt's own menus or dialogs shows at a time. A
    // number's menu is a line of text's with two entries more, and Select All
    // its own.
    void no_two_of_qts_texts_take_the_same_letter_data() {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QStringList>("shown");
        const std::vector<std::pair<QString, QStringList>> places{
            {u"number"_s,
             {u"QLineEdit: &Undo"_s, u"QLineEdit: &Redo"_s, u"QLineEdit: Cu&t"_s,
              u"QLineEdit: &Copy"_s, u"QLineEdit: &Paste"_s, u"QAbstractSpinBox: &Select All"_s,
              u"QAbstractSpinBox: &Step up"_s, u"QAbstractSpinBox: Step &down"_s}},
            {u"text"_s,
             {u"QWidgetTextControl: &Undo"_s, u"QWidgetTextControl: &Redo"_s,
              u"QWidgetTextControl: Cu&t"_s, u"QWidgetTextControl: &Copy"_s,
              u"QWidgetTextControl: &Paste"_s, u"QWidgetTextControl: Copy &Link Location"_s}},
            {u"open a file"_s,
             {u"QFileDialog: &Look in:"_s, u"QFileDialog: File &name:"_s,
              u"QFileDialog: Files of &type:"_s, u"QFileDialog: &Open"_s}},
            {u"save a file"_s,
             {u"QFileDialog: &Look in:"_s, u"QFileDialog: File &name:"_s,
              u"QFileDialog: Files of &type:"_s, u"QFileDialog: &Save"_s}},
            {u"choose a folder"_s,
             {u"QFileDialog: &Look in:"_s, u"QFileDialog: Files of &type:"_s,
              u"QFileDialog: &Choose"_s}},
            {u"file"_s,
             {u"QFileDialog: &Rename"_s, u"QFileDialog: &Delete"_s,
              u"QFileDialog: Show &hidden files"_s, u"QFileDialog: &New Folder"_s}},
            {u"question"_s,
             {u"QPlatformTheme: &Yes"_s, u"QPlatformTheme: Yes to &All"_s, u"QPlatformTheme: &No"_s,
              u"QPlatformTheme: N&o to All"_s}},
            {u"colour"_s,
             {u"QColorDialog: &Basic colors"_s, u"QColorDialog: &Pick Screen Color"_s,
              u"QColorDialog: &Custom colors"_s, u"QColorDialog: &Add to Custom Colors"_s,
              u"QColorDialog: Hu&e:"_s, u"QColorDialog: &Sat:"_s, u"QColorDialog: &Val:"_s,
              u"QColorDialog: &Red:"_s, u"QColorDialog: &Green:"_s, u"QColorDialog: Bl&ue:"_s,
              u"QColorDialog: A&lpha channel:"_s, u"QColorDialog: &HTML:"_s}}};
        for (const Language language : kLanguages) {
            if (language == Language::English) {
                continue;  // Qt's own words, and its own letters.
            }
            for (const auto& [place, shown] : places) {
                const QString key = language_key(language);
                QTest::newRow(qPrintable(key + u' ' + place)) << key << shown;
            }
        }
    }
    void no_two_of_qts_texts_take_the_same_letter() {
        QFETCH(QString, key);
        QFETCH(QStringList, shown);
        QStringList translations;
        for (const Written& message : written_in(u":/lilivy/translations/qt_%1.ts"_s.arg(key))) {
            if (shown.contains(message.context + u": "_s + message.source)) {
                QVERIFY2(!mnemonic(message.translation).isEmpty(), qPrintable(message.source));
                translations << message.translation;
            }
        }
        QCOMPARE(translations.size(), shown.size());
        QVERIFY2(!share_a_letter(translations), qPrintable(translations.join(u", "_s)));
    }
};

}  // namespace

std::unique_ptr<QObject> make_language_tests() { return std::make_unique<LanguageTest>(); }

}  // namespace lilivy::ui::test

#include "language_test.moc"
