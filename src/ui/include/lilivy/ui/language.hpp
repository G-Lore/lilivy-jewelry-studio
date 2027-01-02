// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QTranslator>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "lilivy/core/message.hpp"

class QApplication;
class QIODevice;
class QObject;

namespace lilivy::ui {

/// The interface's languages (ADR031), chosen in View > Language. English is
/// what the source is written in, and what shows where a translation is
/// missing.
enum class Language : std::uint8_t {
    English,
    Spanish,
    PortugueseBrazil,
    PortuguesePortugal,
    French,
};

/// Every language, in declaration order, which is the menu's.
inline constexpr std::array kLanguages{Language::English, Language::Spanish,
                                       Language::PortugueseBrazil, Language::PortuguesePortugal,
                                       Language::French};

/// The setting (`QSettings`) that keeps the language, by its key.
inline constexpr QStringView kLanguageSetting = u"ui/language";

/// The word a language is kept under in the settings, and named by in its
/// files: `en`, `es`, `pt_BR`, `pt_PT` or `fr`.
[[nodiscard]] QString language_key(Language language);

/// The language's own name for itself, never translated: "Español". A
/// person who reads no other language finds it by that.
[[nodiscard]] QString language_title(Language language);

/// The language for a person who reads `ui_languages`, the most wanted first,
/// as `QLocale::uiLanguages` lists them ("es-AR"): the first that is one of
/// ours, of whatever region, or English when none is. Portuguese is Brazil's
/// unless it names another region.
[[nodiscard]] Language language_for(const QStringList& ui_languages);

/// Whether the program has `language`: its files are built in, or it is
/// English. Only these are offered.
[[nodiscard]] bool has_language(Language language);

/// The language to start in: the one kept in the settings, or, with none
/// kept or one the program does not have, the first of `ui_languages` that it
/// does have, as `language_for` reads them; English when it has none.
[[nodiscard]] Language kept_language(const QStringList& ui_languages);

/// Puts `app` in `language`, before its first widget: text already shown is
/// not translated again. In every language numbers are written with a decimal
/// point and no grouping, whatever the system's are, as the command line
/// takes them; `DecimalSpinBox` is the field for one. Called again, the new
/// language takes the place of the former.
void install_language(QApplication& app, Language language);

/// Starts `program` again with `arguments`, in a process of its own, as this
/// one ends after a change of language. Where that fails, a message box
/// (`restart_failed`) says so and that Lilivy has to be opened by hand, and
/// this returns once it is closed: the window is gone by then, and a program
/// that only went away would look like a crash.
void start_again(const QString& program, const QStringList& arguments);

/// The language `install_language` last put the application in, which is what
/// its windows show; English before any.
[[nodiscard]] Language current_language();

/// `message`, of any layer, in the language the application is in: each of
/// its texts translated, the messages it has as values too, and the values
/// where the translation wants them.
[[nodiscard]] QString translated(const core::Message& message);

/// Each of `sources`, texts of `context`, in every language the program has,
/// English first. Reads their files each time it is called.
[[nodiscard]] std::vector<QStringList> in_every_language(const char* context,
                                                         std::span<const char* const> sources);

/// Translations read from Qt Linguist's `.ts` files, the form they are
/// edited and reviewed in, with no compiled `.qm` between (ADR031).
///
/// A message is found by its context, its English text and its comment, all
/// three exact. One that is absent, unfinished or empty translates to
/// nothing, so that Qt shows the English. Messages with plural forms are not
/// read: the interface writes "1 object" and "%1 objects" as two texts.
///
/// `translate` may be called from any thread once no more files are added.
class TsTranslator final : public QTranslator {
    Q_OBJECT

public:
    explicit TsTranslator(Language language, QObject* parent = nullptr);

    /// The language it was made for, whatever its files say.
    [[nodiscard]] Language target() const noexcept { return target_; }

    /// Adds the messages of the file `ts`, open for reading, in place of any
    /// already there for the same text. Returns false, and adds nothing, for
    /// one that is not a whole and well-formed `.ts` file.
    [[nodiscard]] bool add(QIODevice& ts);

    [[nodiscard]] QString translate(const char* context, const char* source, const char* comment,
                                    int n) const override;
    [[nodiscard]] bool isEmpty() const override;

private:
    Language target_;
    QHash<QByteArray, QString> messages_;
};

}  // namespace lilivy::ui
