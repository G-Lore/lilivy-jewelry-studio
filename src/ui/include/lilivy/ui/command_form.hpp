// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lilivy::ui {

/// What a field of a form holds.
enum class FieldKind : std::uint8_t {
    Choice,  ///< One of a list, each a word the command line reads.
    Length,  ///< Millimetres.
    Count,   ///< A whole number.
    Angle,   ///< Degrees.
    Number,  ///< A number with no unit.
};

/// What a form's fields hold, by the fields' keys: each value as the command
/// line writes it (`us`, `7.25`, `1.8`). A field left out has no entry.
using FormValues = std::map<std::string, QString, std::less<>>;

/// One choice of a list: the word the command line reads, and what a person
/// reads, translated.
struct FormChoice {
    QString word;
    QString title;
};

/// The least and the most a field that is a number takes.
struct FormRange {
    double least = 0.0;
    double most = 0.0;
};

/// One field of a form: one argument of its command. Its texts are marked for
/// translation in the context `lilivy::ui::CommandForm`.
struct FormField {
    /// The argument's own name in the command's spec (`top width`).
    std::string_view key;
    const char* title;
    FieldKind kind;
    /// What it holds the first time, as the command line writes it.
    std::string_view first;
    /// Of a number; from `core`, which refuses what is outside it.
    FormRange range = {};
    /// Of a `Choice`: the list, from `core`, given what the fields before it
    /// hold.
    std::vector<FormChoice> (*choices)(const FormValues& values) = nullptr;
    /// Of a `Choice` whose list hangs on a field before it, and only of one:
    /// the word of the new list, that for `after`, nearest to what the field
    /// says in `before`. Empty if there is none.
    QString (*nearest)(const FormValues& before, const FormValues& after) = nullptr;
    /// Whether the command does without it.
    bool optional = false;
    /// The text of a tick box over this field, of an optional one only: while
    /// it is off, this field and those after it are left out.
    const char* tick = nullptr;
};

/// The form of one command: its fields, in the order of its arguments.
struct CommandForm {
    std::string_view command;
    std::span<const FormField> fields;
};

/// The form of the command named `command`, in full; null where a command
/// has none, and its button asks for its arguments in the Command dock.
[[nodiscard]] const CommandForm* form_of(std::string_view command);

/// Every form there is.
[[nodiscard]] std::span<const CommandForm> command_forms();

/// A field's or a tick box's text, translated.
[[nodiscard]] QString form_text(const char* text);

/// The line a person would type for `form` holding `values`: the command's
/// name and each value in order, in quotes where it holds a space. It ends
/// before the first field left out, since a line can leave out no argument
/// but its last ones. A value that holds a `"` cannot be typed, and must not
/// be given.
[[nodiscard]] QString compose_line(const CommandForm& form, const FormValues& values);

}  // namespace lilivy::ui
