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
    Choice,   ///< One of a list, each a word the command line reads.
    Length,   ///< Millimetres.
    Count,    ///< A whole number.
    Angle,    ///< Degrees.
    Number,   ///< A number with no unit.
    GemSize,  ///< A stone's diameter (`6.5`), or its length and width (`7x5`).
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
    /// Of a `GemSize`, what its one number is called; one with two calls them
    /// the length and the width.
    const char* title;
    FieldKind kind;
    /// What it holds the first time, as the command line writes it.
    std::string_view first;
    /// Of a number, or of a `GemSize`'s length, whose width follows from the
    /// cut the field `cut` before it holds (`core::gem_widths`); from `core`, which refuses what is
    /// outside it, or, where `core` sets no bound, wider than any jewel needs.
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
    /// it is off, this field and those after it are left out, their own tick
    /// boxes too.
    const char* tick = nullptr;
};

/// What a slot of a form takes (`suits`, `form_slots.hpp`).
enum class SlotKind : std::uint8_t {
    Body,             ///< A solid or a surface that is no gem.
    Solid,            ///< A solid that is no gem.
    Curve,            ///< Any curve.
    FlatClosedCurve,  ///< A closed curve that lies flat.
    Gem,              ///< A gem.
};

/// Something a command needs selected, which its form asks for: a row that
/// names what was picked, or says to click it.
struct FormSlot {
    const char* title;
    SlotKind kind;
    /// Whether it takes any number of them, one at least.
    bool several;
};

/// The form of one command: its fields, in the order of its arguments, and
/// what it needs selected, in the order it takes them.
struct CommandForm {
    std::string_view command;
    std::span<const FormField> fields;
    std::span<const FormSlot> slots;
    /// Whether the command then waits for points on surfaces, and makes one
    /// thing at each: the form's button places, and does not create.
    bool places = false;
};

/// The form of the command named `command`, in full; null where a command
/// has none, and its button asks for its arguments in the Command dock.
[[nodiscard]] const CommandForm* form_of(std::string_view command);

/// Every form there is.
[[nodiscard]] std::span<const CommandForm> command_forms();

/// A field's, a slot's or a tick box's text, translated.
[[nodiscard]] QString form_text(const char* text);

/// The line a person would type for `form` holding `values`: the command's
/// name and each value in order, in quotes where it holds a space. It ends
/// before the first field left out, since a line can leave out no argument
/// but its last ones. A value that holds a `"` cannot be typed, and must not
/// be given.
[[nodiscard]] QString compose_line(const CommandForm& form, const FormValues& values);

}  // namespace lilivy::ui
