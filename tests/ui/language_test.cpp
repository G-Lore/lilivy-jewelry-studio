// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/language.hpp"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QByteArray>
#include <QCoreApplication>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QIODevice>
#include <QLocale>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTest>
#include <QTimer>
#include <QValidator>
#include <QtLogging>

#include <memory>
#include <utility>

#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/main_window.hpp"
#include "suites.hpp"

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
        QSettings{}.setValue(kLanguageSetting, u"en"_s);
        QCOMPARE(kept_language({u"es-AR"_s}), Language::English);
        QVERIFY(has_language(Language::English));
    }
};

}  // namespace

std::unique_ptr<QObject> make_language_tests() { return std::make_unique<LanguageTest>(); }

}  // namespace lilivy::ui::test

#include "language_test.moc"
