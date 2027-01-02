// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/language.hpp"

#include <QApplication>
#include <QByteArray>
#include <QByteArrayView>
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QIODevice>
#include <QLocale>
#include <QMessageBox>
#include <QObject>
#include <QProcess>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QTranslator>
#include <QXmlStreamReader>
#include <QtGlobal>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/core/message.hpp"
#include "lilivy/ui/make_child.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// The object name of the translator `install_language` gives the
/// application, by which it finds the one to replace.
constexpr QStringView kTranslatorName = u"lilivy_language";

/// The context of the texts of a `core::Message`.
constexpr const char* kMessages = "Message";
static_assert(core::kMessageContext == kMessages);

/// The files of a language: our own texts, kept by lupdate, and those of
/// the libraries we show, written by hand.
constexpr std::array kFiles{QStringView(u"lilivy"), QStringView(u"qt")};

/// Where the program holds `file` of `language`.
QString file_path(QStringView file, Language language) {
    return u":/lilivy/translations/%1_%2.ts"_s.arg(file, language_key(language));
}

/// What a message is found by. No part holds a null byte.
QByteArray message_key(QByteArrayView context, QByteArrayView source, QByteArrayView comment) {
    QByteArray key;
    key.reserve(context.size() + source.size() + comment.size() + 2);
    key.append(context).append('\0').append(source).append('\0').append(comment);
    return key;
}

/// One `<message>`, as far as it matters here.
struct Message {
    QString source;
    QString comment;
    QString translation;  ///< Empty for one that is not finished.
};

/// Reads the `<message>` that `xml` is at the start of. A plural one comes
/// back without a translation.
Message read_message(QXmlStreamReader& xml) {
    const bool plural = xml.attributes().hasAttribute("numerus"_L1);
    Message message;
    while (xml.readNextStartElement()) {
        if (xml.name() == "source"_L1) {
            message.source = xml.readElementText();
        } else if (xml.name() == "comment"_L1) {
            message.comment = xml.readElementText();
        } else if (xml.name() == "translation"_L1 && !plural &&
                   // Unfinished, or of a text that is gone.
                   !xml.attributes().hasAttribute("type"_L1)) {
            message.translation = xml.readElementText();
        } else {
            xml.skipCurrentElement();
        }
    }
    return message;
}

/// Reads the `<context>` that `xml` is at the start of into `messages`. Its
/// name comes first in it.
void read_context(QXmlStreamReader& xml, QHash<QByteArray, QString>& messages) {
    QByteArray context;
    while (xml.readNextStartElement()) {
        if (xml.name() == "name"_L1) {
            context = xml.readElementText().toUtf8();
        } else if (xml.name() == "message"_L1) {
            const Message message = read_message(xml);
            if (!message.translation.isEmpty()) {
                messages.insert(
                    message_key(context, message.source.toUtf8(), message.comment.toUtf8()),
                    message.translation);
            }
        } else {
            xml.skipCurrentElement();
        }
    }
}

/// The language `tag` ("es", "pt-PT", "es-Latn-AR") names, of ours.
std::optional<Language> language_of(const QString& tag) {
    const QStringList parts = QString(tag).replace(u'_', u'-').split(u'-');
    const QString& language = parts.first();
    const auto is = [&language](QLatin1StringView code) {
        return language.compare(code, Qt::CaseInsensitive) == 0;
    };
    if (is("en"_L1)) {
        return Language::English;
    }
    if (is("es"_L1)) {
        return Language::Spanish;
    }
    if (is("fr"_L1)) {
        return Language::French;
    }
    if (is("pt"_L1)) {
        // The region is the part of two letters; a script has four.
        const auto region = std::find_if(parts.begin() + 1, parts.end(),
                                         [](const QString& part) { return part.size() == 2; });
        return region == parts.end() || region->compare("BR"_L1, Qt::CaseInsensitive) == 0
                   ? Language::PortugueseBrazil
                   : Language::PortuguesePortugal;
    }
    return std::nullopt;
}

/// Adds the messages of `file` of the language of `translator` to it, or
/// says that they cannot be read.
void add_file(TsTranslator& translator, QStringView name) {
    QFile file(file_path(name, translator.target()));
    if (!file.open(QIODevice::ReadOnly) || !translator.add(file)) {
        qWarning("The translations in %ls cannot be read", qUtf16Printable(file.fileName()));
    }
}

/// The translator `install_language` gave `app`, or null in English.
TsTranslator* installed(const QCoreApplication& app) {
    return app.findChild<TsTranslator*>(kTranslatorName.toString(), Qt::FindDirectChildrenOnly);
}

}  // namespace

QString language_key(Language language) {
    switch (language) {
        case Language::English:
            return u"en"_s;
        case Language::Spanish:
            return u"es"_s;
        case Language::PortugueseBrazil:
            return u"pt_BR"_s;
        case Language::PortuguesePortugal:
            return u"pt_PT"_s;
        case Language::French:
            return u"fr"_s;
    }
    return {};
}

QString language_title(Language language) {
    switch (language) {
        case Language::English:
            return u"English"_s;
        case Language::Spanish:
            return u"Español"_s;
        case Language::PortugueseBrazil:
            return u"Português (Brasil)"_s;
        case Language::PortuguesePortugal:
            return u"Português (Portugal)"_s;
        case Language::French:
            return u"Français"_s;
    }
    return {};
}

Language language_for(const QStringList& ui_languages) {
    const auto ours = std::ranges::find_if(
        ui_languages, [](const QString& tag) { return language_of(tag).has_value(); });
    return ours == ui_languages.end() ? Language::English
                                      : language_of(*ours).value_or(Language::English);
}

bool has_language(Language language) {
    return language == Language::English ||
           std::ranges::all_of(kFiles, [language](QStringView file) {
               return QFile::exists(file_path(file, language));
           });
}

Language kept_language(const QStringList& ui_languages) {
    const QString key = QSettings{}.value(kLanguageSetting).toString();
    const std::span languages{kLanguages};
    const auto kept = std::ranges::find(languages, key, language_key);
    if (kept != languages.end() && has_language(*kept)) {
        return *kept;
    }
    QStringList there = ui_languages;
    there.removeIf([](const QString& tag) {
        const std::optional<Language> language = language_of(tag);
        return language && !has_language(*language);
    });
    return language_for(there);
}

void install_language(QApplication& app, Language language) {
    // The C locale: a decimal point, and no grouping. Not the language's own:
    // a decimal comma would not go back into the command line, where the
    // comma parts the coordinates of a point.
    QLocale::setDefault(QLocale::c());
    if (auto* const former = installed(app)) {
        QCoreApplication::removeTranslator(former);
        former->setObjectName(QString{});
        former->deleteLater();
    }
    if (language == Language::English) {
        return;
    }
    auto& translator = make_child<TsTranslator>(app, language);
    translator.setObjectName(kTranslatorName);
    for (const QStringView name : kFiles) {
        add_file(translator, name);
    }
    QCoreApplication::installTranslator(&translator);
}

void start_again(const QString& program, const QStringList& arguments) {
    if (QProcess::startDetached(program, arguments)) {
        return;
    }
    qWarning("Lilivy could not be started again");
    const auto text = [](const char* source) {
        return QCoreApplication::translate("lilivy::ui::Restart", source);
    };
    QMessageBox failed(
        QMessageBox::Warning, text(QT_TRANSLATE_NOOP("lilivy::ui::Restart", "Language")),
        text(QT_TRANSLATE_NOOP("lilivy::ui::Restart", "Lilivy could not be started again.")),
        QMessageBox::Ok);
    failed.setObjectName(u"restart_failed"_s);
    failed.setInformativeText(text(QT_TRANSLATE_NOOP(
        "lilivy::ui::Restart",
        "Nothing is lost. Open Lilivy yourself: it starts in the language you chose.")));
    failed.exec();
}

Language current_language() {
    const auto* const app = QCoreApplication::instance();
    const auto* const translator = app == nullptr ? nullptr : installed(*app);
    return translator == nullptr ? Language::English : translator->target();
}

QString translated(const core::Message& message) {
    return QString::fromStdString(message.text([](const char* english) {
        return QCoreApplication::translate(kMessages, english).toStdString();
    }));
}

std::vector<QStringList> in_every_language(const char* context,
                                           std::span<const char* const> sources) {
    std::vector<QStringList> all;
    all.reserve(sources.size());
    std::ranges::transform(sources, std::back_inserter(all), [](const char* source) {
        return QStringList{QString::fromUtf8(source)};
    });
    for (const Language language : kLanguages) {
        if (language == Language::English || !has_language(language)) {
            continue;
        }
        TsTranslator translator(language);
        add_file(translator, kFiles.front());
        for (std::size_t index = 0; index < sources.size(); ++index) {
            const QString text = translator.translate(context, sources[index], nullptr, -1);
            if (!text.isEmpty()) {
                all.at(index) << text;
            }
        }
    }
    return all;
}

TsTranslator::TsTranslator(Language language, QObject* parent)
    : QTranslator(parent), target_{language} {}

bool TsTranslator::add(QIODevice& ts) {
    QXmlStreamReader xml(&ts);
    if (!xml.readNextStartElement() || xml.name() != "TS"_L1) {
        return false;
    }
    QHash<QByteArray, QString> messages;
    while (xml.readNextStartElement()) {
        if (xml.name() == "context"_L1) {
            read_context(xml, messages);
        } else {
            xml.skipCurrentElement();
        }
    }
    if (xml.hasError()) {
        return false;
    }
    messages_.insert(messages);
    return true;
}

QString TsTranslator::translate(const char* context, const char* source, const char* comment,
                                int /*n*/) const {
    return messages_.value(message_key(context, source, comment));
}

bool TsTranslator::isEmpty() const { return messages_.isEmpty(); }

}  // namespace lilivy::ui
