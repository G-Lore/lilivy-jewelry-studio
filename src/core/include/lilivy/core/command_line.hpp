// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

/// Why a command line was rejected, and where: `column` counts characters
/// (Unicode code points) from 1, so a caret can be drawn under it.
struct CommandError {
    std::size_t column = 1;
    Message message;

    friend bool operator==(const CommandError& lhs, const CommandError& rhs) = default;
};

/// What a token is, as the tokenizer sees it.
enum class TokenKind : std::uint8_t {
    Word,    ///< A bare word that is not a number.
    Number,  ///< A bare word that starts like a number: a digit, or `.` or
             ///< `-` before one. It may carry a unit suffix (`10mm`).
    Quoted,  ///< Text in double quotes, which may hold spaces.
};

/// One token of a command line. `text` is the token as typed, without the
/// quotes of a quoted one; `column` is where it starts (its opening quote,
/// for a quoted one).
struct Token {
    TokenKind kind;
    std::string text;
    std::size_t column;

    friend bool operator==(const Token& lhs, const Token& rhs) = default;
};

/// Splits `line` at spaces and tabs into words, numbers and quoted strings.
/// A quoted string runs from a `"` at the start of a token to the next `"`,
/// which must end the token; there are no escapes. Rejects an unterminated
/// quote, at the column of its opening quote.
[[nodiscard]] std::expected<std::vector<Token>, CommandError> tokenize(std::string_view line);

/// Which handler runs a command. The parser only passes it through: what a
/// command does is up to the layer that executes it, which chooses the ids.
class HandlerId final {
public:
    constexpr explicit HandlerId(std::uint32_t value) noexcept : value_{value} {}

    [[nodiscard]] constexpr std::uint32_t value() const noexcept { return value_; }

    friend constexpr auto operator<=>(const HandlerId& lhs,
                                      const HandlerId& rhs) noexcept = default;

private:
    std::uint32_t value_;
};

/// What an argument must be.
enum class ArgumentKind : std::uint8_t {
    Length,  ///< A number, in millimetres; an `mm` suffix is allowed.
    Text,    ///< Any token, as text: a name, say.
    Point,   ///< `x,y,z`, or `x,y` with z 0: lengths, each with an optional
             ///< `mm`, and no spaces between them.
    Count,   ///< A whole number, 1 or more.
    Angle,   ///< A number, in degrees; a `deg` suffix is allowed.
    Number,  ///< A plain number, with no unit: a factor.
};

/// One argument of a command: its name, for messages (`x`, `name`), and
/// its kind. The last argument of a command may repeat: it is then given
/// `least` times or more, and every token left after the others is one of it
/// (the points of a polyline, two at least). Arguments at the end may be optional: a line may
/// stop before them, and the command then takes its own defaults. An
/// optional argument follows every required one, and does not repeat.
struct ArgumentSpec {
    std::string name;
    ArgumentKind kind;
    bool repeats = false;
    bool optional = false;
    std::size_t least = 1;  ///< Of one that repeats, the fewest that make sense.
};

/// The fewest arguments a command that takes `arguments` can run with: the
/// required ones, and of one that repeats as many as its `least`.
[[nodiscard]] std::size_t fewest_arguments(std::span<const ArgumentSpec> arguments) noexcept;

/// A command: its name, one or more lowercase words (`box`, `layer new`),
/// the arguments it takes, in order, and the handler that runs it.
struct CommandSpec {
    std::string name;
    std::vector<ArgumentSpec> arguments;
    HandlerId handler;
};

/// A parsed argument, and the column its token starts at, for an error a
/// handler finds later (no layer of that name, say).
struct Argument {
    std::variant<Millimetres, std::string, Point3, std::uint32_t, Degrees, double> value;
    std::size_t column;
};

/// A command line that names a command and gives it the arguments it takes.
struct ParsedCommand {
    HandlerId handler;
    std::string name;  ///< The command's full name, however it was typed.
    std::vector<Argument> arguments;
};

/// `line` as one argument of the kind `argument` takes: the answer to a
/// prompt for it. The line must hold that one token; columns count from the
/// start of `line`. Rejects an empty line and a second token.
[[nodiscard]] std::expected<Argument, CommandError> parse_argument(std::string_view line,
                                                                   const ArgumentSpec& argument);

/// Why a command could not be registered.
enum class RegistryError : std::uint8_t {
    InvalidName,        ///< Empty, or a word that is not lowercase ASCII letters.
    DuplicateName,      ///< Another command has the name.
    NameClash,          ///< The name's words begin another command's name, or the
                        ///< other way round (`layer` beside `layer new`).
    MisplacedRepeat,    ///< An argument other than the last repeats.
    MisplacedOptional,  ///< An optional argument comes before a required one, or repeats.
};

/// The commands a command line can run, and the parser that finds them.
///
/// Each word of a command is matched on its own and ignores ASCII case: a
/// word typed in full names its command, and so does any prefix that only
/// one command's word at that place starts with (`z e` is `zoom extents`).
/// No command's name begins another's, so the words always end at a
/// command, and its arguments follow.
class CommandRegistry final {
public:
    [[nodiscard]] std::expected<void, RegistryError> add(CommandSpec spec);

    [[nodiscard]] const std::vector<CommandSpec>& commands() const noexcept { return commands_; }

    /// Parses `line` into the command it names and that command's arguments.
    /// The optional ones may be left out, from the first left out on.
    [[nodiscard]] std::expected<ParsedCommand, CommandError> parse(std::string_view line) const;

    /// Parses `line` as `parse` does, but takes a line that stops short of
    /// the command's arguments: those typed are checked and returned, and
    /// those not typed are left for the caller to ask for, one at a time
    /// (`parse_argument`). A repeating argument may be missing altogether.
    /// Too many arguments is still an error.
    [[nodiscard]] std::expected<ParsedCommand, CommandError> parse_leading(
        std::string_view line) const;

    /// The command that `handler` runs, if one does.
    [[nodiscard]] std::optional<std::reference_wrapper<const CommandSpec>> spec_of(
        HandlerId handler) const noexcept;

    /// The names of the commands whose full name starts with `typed`, in
    /// the order they were added, ignoring ASCII case: completions for a
    /// command not yet typed in full.
    [[nodiscard]] std::vector<std::string> completions(std::string_view typed) const;

private:
    [[nodiscard]] std::expected<ParsedCommand, CommandError> parse_with(std::string_view line,
                                                                        bool allow_missing) const;

    std::vector<CommandSpec> commands_;
    std::vector<std::vector<std::string>> words_;  // Each command's name, split at spaces.
};

}  // namespace lilivy::core
