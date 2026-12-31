// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/command_line.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <iterator>
#include <memory>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr std::string_view kSpaces = " \t";

bool is_digit(char character) noexcept { return character >= '0' && character <= '9'; }

bool is_lower(char character) noexcept { return character >= 'a' && character <= 'z'; }

char to_lower(char character) noexcept {
    return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a')
                                                : character;
}

std::string lowered(std::string_view text) {
    std::string result(text);
    std::ranges::transform(result, result.begin(), to_lower);
    return result;
}

/// Whether `character` continues a UTF-8 sequence rather than starting one.
bool is_continuation(char character) noexcept {
    constexpr unsigned kMask = 0xC0U;
    constexpr unsigned kContinuation = 0x80U;
    return (static_cast<unsigned char>(character) & kMask) == kContinuation;
}

/// The column of the byte at `offset` in `line`, counting code points from 1.
std::size_t column_of(std::string_view line, std::size_t offset) {
    const std::string_view before = line.substr(0, offset);
    return 1 + static_cast<std::size_t>(std::ranges::count_if(
                   before, [](char character) { return !is_continuation(character); }));
}

/// The column just past the end of `line`: where a missing argument goes.
std::size_t end_column(std::string_view line) { return column_of(line, line.size()); }

/// Whether a bare token starts like a number: a digit, maybe after a `-`
/// and then a `.`.
bool starts_like_number(std::string_view text) noexcept {
    if (text.starts_with('-')) {
        text.remove_prefix(1);
    }
    if (text.starts_with('.')) {
        text.remove_prefix(1);
    }
    return !text.empty() && is_digit(text.front());
}

/// `words`, one or more, as "a, b or c".
Message listed(std::span<const std::string> words) {
    const std::string& last = words.back();
    if (words.size() == 1) {
        return Message::verbatim(last);
    }
    const std::span<const std::string> rest = words.first(words.size() - 1);
    const std::string before = std::accumulate(
        std::next(rest.begin()), rest.end(), rest.front(),
        [](std::string text, const std::string& word) { return std::move(text) + ", " + word; });
    return Message{marked("Message", "%1 or %2"), before, last};
}

/// How `spec` is typed: `box <x> <y> <z>`.
std::string usage(const CommandSpec& spec) {
    return std::accumulate(spec.arguments.begin(), spec.arguments.end(), spec.name,
                           [](std::string text, const ArgumentSpec& argument) {
                               if (argument.optional) {
                                   return std::move(text) + " [<" + argument.name + ">]";
                               }
                               return std::move(text) + " <" + argument.name +
                                      (argument.repeats ? ">..." : ">");
                           });
}

/// The error at `column` that `text` says, with `values` in its places.
template <typename... Values>
std::unexpected<CommandError> error_at(std::size_t column, TextFor<sizeof...(Values)> text,
                                       const Values&... values) {
    return std::unexpected(CommandError{.column = column, .message = Message{text, values...}});
}

/// The column of the byte at `offset` in the text of `token`, a bare token
/// (a quoted one's text starts a column after it).
std::size_t column_in(const Token& token, std::size_t offset) {
    return token.column + column_of(token.text, offset) - 1;
}

/// `text`, a number with an optional `mm`, as a length. `what` names it in
/// messages and `column` is where `text` starts.
std::expected<Millimetres, CommandError> length_of(std::string_view text, std::size_t column,
                                                   const Message& what) {
    // from_chars also reads `inf` and `nan`, which are not lengths.
    double value = 0.0;
    const char* const end = std::to_address(text.end());
    const auto [rest, error] = std::from_chars(std::to_address(text.begin()), end, value);
    if (!starts_like_number(text) || error != std::errc{}) {
        return error_at(column, marked("Message", "%1 is not a usable length: '%2'"), what, text);
    }
    const std::string_view unit(rest, end);
    if (!unit.empty() && lowered(unit) != "mm") {
        return error_at(column, marked("Message", "Unknown unit '%1' in '%2': lengths are in mm"),
                        unit, text);
    }
    return Millimetres{value};
}

/// `token` as a length in millimetres.
std::expected<Millimetres, CommandError> to_length(const Token& token,
                                                   const ArgumentSpec& argument) {
    if (token.kind != TokenKind::Number) {
        return error_at(token.column, marked("Message", "<%1> must be a length, not '%2'"),
                        argument.name, token.text);
    }
    return length_of(token.text, token.column, Message::verbatim("<" + argument.name + ">"));
}

/// `token` as a point: `x,y,z`, or `x,y` with z 0. Each coordinate is
/// reported at its own column.
std::expected<Point3, CommandError> to_point(const Token& token, const ArgumentSpec& argument) {
    const auto not_a_point = [&token, &argument] {
        return error_at(token.column,
                        marked("Message", "<%1> must be a point x,y or x,y,z, not '%2'"),
                        argument.name, token.text);
    };
    if (token.kind != TokenKind::Number) {
        return not_a_point();
    }
    constexpr std::size_t kMaxCoordinates = 3;
    std::array<double, kMaxCoordinates> coordinates{};
    std::size_t count = 0;
    std::size_t start = 0;
    for (const auto part : std::views::split(std::string_view(token.text), ',')) {
        const std::string_view text(part.begin(), part.end());
        const std::size_t column = column_in(token, start);
        start += text.size() + 1;
        // An empty part first: `1,2,3,` has a stray comma, not a fourth
        // coordinate.
        if (text.empty()) {
            return error_at(column, marked("Message", "A coordinate is missing in '%1'"),
                            token.text);
        }
        if (count == kMaxCoordinates) {
            return error_at(column,
                            marked("Message", "A point has at most three coordinates: '%1'"),
                            token.text);
        }
        const auto length = length_of(
            text, column, Message{marked("Message", "A coordinate of <%1>"), argument.name});
        if (!length) {
            return std::unexpected(length.error());
        }
        coordinates.at(count) = length->value();
        ++count;
    }
    if (count < 2) {
        return not_a_point();
    }
    return Point3{.x = coordinates[0], .y = coordinates[1], .z = coordinates[2]};
}

/// `token` as a count: a whole number, 1 or more.
std::expected<std::uint32_t, CommandError> to_count(const Token& token,
                                                    const ArgumentSpec& argument) {
    std::uint32_t value = 0;
    const char* const end = std::to_address(token.text.end());
    const auto [rest, error] = std::from_chars(token.text.data(), end, value);
    if (token.kind != TokenKind::Number || error != std::errc{} || rest != end || value == 0) {
        return error_at(token.column,
                        marked("Message", "<%1> must be a whole number, 1 or more, not '%2'"),
                        argument.name, token.text);
    }
    return value;
}

/// `token` as a number with an optional suffix `unit` (in any case), or
/// none at all with an empty `unit`; `refusal` says what it must be, of the
/// argument's name and the token's text.
std::expected<double, CommandError> to_number(const Token& token, const ArgumentSpec& argument,
                                              std::string_view unit, TextFor<2> refusal) {
    const auto refused = [&token, &argument, refusal] {
        return error_at(token.column, refusal, argument.name, token.text);
    };
    if (token.kind != TokenKind::Number) {
        return refused();
    }
    // from_chars also reads `inf` and `nan`, which are not numbers here.
    double value = 0.0;
    const char* const end = std::to_address(token.text.end());
    const auto [rest, error] = std::from_chars(token.text.data(), end, value);
    if (error != std::errc{} || !std::isfinite(value)) {
        return refused();
    }
    const std::string_view suffix(rest, end);
    // What follows the number is a unit only if it is a word: `1,0,0` is a
    // point, not 1 in a unit called `,0,0`.
    if (!suffix.empty() && std::isalpha(static_cast<unsigned char>(suffix.front())) == 0) {
        return refused();
    }
    if (!suffix.empty() && unit.empty()) {
        return error_at(token.column,
                        marked("Message", "<%1> must be a number with no unit, not '%2'"),
                        argument.name, token.text);
    }
    if (!suffix.empty() && lowered(suffix) != unit) {
        return error_at(token.column,
                        marked("Message", "Unknown unit '%1' in '%2': angles are in %3"), suffix,
                        token.text, unit);
    }
    return value;
}

/// `token` converted to the kind `argument` takes.
std::expected<Argument, CommandError> to_argument(const Token& token,
                                                  const ArgumentSpec& argument) {
    const auto at = [&token](auto value) {
        return Argument{.value = std::move(value), .column = token.column};
    };
    switch (argument.kind) {
        case ArgumentKind::Length:
            return to_length(token, argument).transform(at);
        case ArgumentKind::Text:
            return at(token.text);
        case ArgumentKind::Point:
            return to_point(token, argument).transform(at);
        case ArgumentKind::Count:
            return to_count(token, argument).transform(at);
        case ArgumentKind::Angle:
            return to_number(token, argument, "deg",
                             marked("Message", "<%1> must be an angle in degrees, not '%2'"))
                .transform([&at](double value) { return at(Degrees{value}); });
        case ArgumentKind::Number:
            return to_number(token, argument, "",
                             marked("Message", "<%1> must be a number, not '%2'"))
                .transform(at);
    }
    std::unreachable();
}

/// The word of `options` that `token` names: the one it spells out, or else
/// the only one it begins (ignoring ASCII case). `matched` is the command's
/// name so far, empty for the first word.
std::expected<std::string, CommandError> choose(const Token& token,
                                                std::span<const std::string> options,
                                                const std::string& matched) {
    if (token.kind != TokenKind::Word) {
        if (matched.empty()) {
            return error_at(token.column, marked("Message", "Expected a command, not '%1'"),
                            token.text);
        }
        return error_at(token.column, marked("Message", "Expected %1 after '%2'"), listed(options),
                        matched);
    }
    std::string typed = lowered(token.text);
    if (std::ranges::contains(options, typed)) {
        return typed;
    }
    std::vector<std::string> matches;
    std::ranges::copy_if(options, std::back_inserter(matches),
                         [&typed](const std::string& option) { return option.starts_with(typed); });
    if (matches.empty() && matched.empty()) {
        return error_at(token.column, marked("Message", "Unknown command '%1'"), token.text);
    }
    if (matches.empty()) {
        return error_at(token.column, marked("Message", "'%1' has no '%2': expected %3"), matched,
                        token.text, listed(options));
    }
    if (matches.size() > 1) {
        return error_at(token.column, marked("Message", "'%1' is ambiguous: %2"), token.text,
                        listed(matches));
    }
    return matches.front();
}

/// `spec` with the arguments `given`, each converted to its kind.
/// `end_column` is where a missing argument is reported, unless
/// `allow_missing`.
std::expected<ParsedCommand, CommandError> arguments_of(const CommandSpec& spec,
                                                        std::span<const Token> given,
                                                        std::size_t end_column,
                                                        bool allow_missing) {
    const std::span<const ArgumentSpec> specs(spec.arguments);
    if (given.size() < fewest_arguments(specs) && !allow_missing) {
        // Past the last spec, what is missing is one more of a repeating last.
        return error_at(end_column, marked("Message", "Missing <%1>; usage: %2"),
                        specs[std::min(given.size(), specs.size() - 1)].name, usage(spec));
    }
    const bool repeats = !specs.empty() && specs.back().repeats;
    if (given.size() > specs.size() && !repeats) {
        return error_at(given[specs.size()].column,
                        marked("Message", "Too many arguments; usage: %1"), usage(spec));
    }
    ParsedCommand parsed{.handler = spec.handler, .name = spec.name, .arguments = {}};
    parsed.arguments.reserve(given.size());
    for (std::size_t index = 0; index < given.size(); ++index) {
        // Every token past the last spec is one more of the repeating last.
        const ArgumentSpec& argument = specs[std::min(index, specs.size() - 1)];
        auto converted = to_argument(given[index], argument);
        if (!converted) {
            return std::unexpected(std::move(converted).error());
        }
        parsed.arguments.push_back(*std::move(converted));
    }
    return parsed;
}

/// The words of a command's name, or nothing if one is not lowercase ASCII
/// letters.
std::optional<std::vector<std::string>> split_name(std::string_view name) {
    if (name.empty()) {
        return std::nullopt;  // Which splits into no words at all.
    }
    std::vector<std::string> words;
    for (const auto word : std::views::split(name, ' ')) {
        const std::string_view text(word.begin(), word.end());
        if (text.empty() || !std::ranges::all_of(text, is_lower)) {
            return std::nullopt;
        }
        words.emplace_back(text);
    }
    return words;
}

}  // namespace

std::size_t fewest_arguments(std::span<const ArgumentSpec> arguments) noexcept {
    // The optional arguments are the last ones (CommandRegistry::add).
    const auto required = static_cast<std::size_t>(std::ranges::count_if(
        arguments, [](const ArgumentSpec& argument) { return !argument.optional; }));
    const bool repeats = !arguments.empty() && arguments.back().repeats;
    return repeats ? required - 1 + arguments.back().least : required;
}

std::expected<std::vector<Token>, CommandError> tokenize(std::string_view line) {
    std::vector<Token> tokens;
    std::size_t at = line.find_first_not_of(kSpaces);
    while (at != std::string_view::npos) {
        const std::size_t column = column_of(line, at);
        std::size_t end = 0;
        if (line.substr(at).starts_with('"')) {
            const std::size_t close = line.find('"', at + 1);
            if (close == std::string_view::npos) {
                return error_at(column, marked("Message", "This quote is never closed"));
            }
            end = close + 1;
            if (end < line.size() &&
                kSpaces.find(line.substr(end).front()) == std::string_view::npos) {
                return error_at(column_of(line, end),
                                marked("Message", "Expected a space after the closing quote"));
            }
            tokens.push_back(Token{.kind = TokenKind::Quoted,
                                   .text = std::string(line.substr(at + 1, close - at - 1)),
                                   .column = column});
        } else {
            end = std::min(line.find_first_of(kSpaces, at), line.size());
            const std::string_view text = line.substr(at, end - at);
            tokens.push_back(
                Token{.kind = starts_like_number(text) ? TokenKind::Number : TokenKind::Word,
                      .text = std::string(text),
                      .column = column});
        }
        at = line.find_first_not_of(kSpaces, end);
    }
    return tokens;
}

std::expected<void, RegistryError> CommandRegistry::add(CommandSpec spec) {
    auto words = split_name(spec.name);
    if (!words) {
        return std::unexpected(RegistryError::InvalidName);
    }
    if (!spec.arguments.empty() &&
        std::ranges::any_of(std::span(spec.arguments).first(spec.arguments.size() - 1),
                            &ArgumentSpec::repeats)) {
        return std::unexpected(RegistryError::MisplacedRepeat);
    }
    // Once one argument is optional, every one after it is, and none repeats.
    const auto first_optional = std::ranges::find_if(spec.arguments, &ArgumentSpec::optional);
    if (std::ranges::any_of(first_optional, spec.arguments.end(), [](const ArgumentSpec& argument) {
            return !argument.optional || argument.repeats;
        })) {
        return std::unexpected(RegistryError::MisplacedOptional);
    }
    for (const std::vector<std::string>& other : words_) {
        if (other == *words) {
            return std::unexpected(RegistryError::DuplicateName);
        }
        const std::size_t shorter = std::min(other.size(), words->size());
        if (std::ranges::equal(std::span(other).first(shorter), std::span(*words).first(shorter))) {
            return std::unexpected(RegistryError::NameClash);
        }
    }
    commands_.push_back(std::move(spec));
    words_.push_back(*std::move(words));
    return {};
}

std::expected<Argument, CommandError> parse_argument(std::string_view line,
                                                     const ArgumentSpec& argument) {
    const auto tokens = tokenize(line);
    if (!tokens) {
        return std::unexpected(tokens.error());
    }
    if (tokens->empty()) {
        return error_at(end_column(line), marked("Message", "Missing <%1>"), argument.name);
    }
    if (tokens->size() > 1) {
        return error_at(tokens->at(1).column, marked("Message", "Type one <%1> only"),
                        argument.name);
    }
    return to_argument(tokens->front(), argument);
}

std::expected<ParsedCommand, CommandError> CommandRegistry::parse(std::string_view line) const {
    return parse_with(line, false);
}

std::expected<ParsedCommand, CommandError> CommandRegistry::parse_leading(
    std::string_view line) const {
    return parse_with(line, true);
}

std::optional<std::reference_wrapper<const CommandSpec>> CommandRegistry::spec_of(
    HandlerId handler) const noexcept {
    const auto found = std::ranges::find(commands_, handler, &CommandSpec::handler);
    if (found == commands_.end()) {
        return std::nullopt;
    }
    return std::cref(*found);
}

std::expected<ParsedCommand, CommandError> CommandRegistry::parse_with(std::string_view line,
                                                                       bool allow_missing) const {
    const auto tokens = tokenize(line);
    if (!tokens) {
        return std::unexpected(tokens.error());
    }
    if (tokens->empty()) {
        return error_at(1, marked("Message", "Type a command"));
    }

    // Narrow the commands down one word at a time. Every candidate's name is
    // longer than the words matched so far; none is a prefix of another, so
    // a candidate whose words are all matched is the only one left.
    std::vector<std::size_t> candidates(commands_.size());
    std::ranges::iota(candidates, std::size_t{0});
    std::string matched;
    std::size_t word = 0;
    while (candidates.size() != 1 || words_.at(candidates.front()).size() != word) {
        std::vector<std::string> options;
        for (const std::size_t candidate : candidates) {
            const std::string& option = words_.at(candidate).at(word);
            if (!std::ranges::contains(options, option)) {
                options.push_back(option);
            }
        }
        if (word >= tokens->size()) {
            return error_at(end_column(line), marked("Message", "'%1' needs one of %2"), matched,
                            listed(options));
        }
        const auto chosen = choose(tokens->at(word), options, matched);
        if (!chosen) {
            return std::unexpected(chosen.error());
        }
        std::erase_if(candidates, [this, word, &chosen](std::size_t candidate) {
            return words_.at(candidate).at(word) != *chosen;
        });
        matched += word == 0 ? *chosen : " " + *chosen;
        ++word;
    }
    return arguments_of(commands_.at(candidates.front()), std::span(*tokens).subspan(word),
                        end_column(line), allow_missing);
}

std::vector<std::string> CommandRegistry::completions(std::string_view typed) const {
    const std::string prefix = lowered(typed);
    std::vector<std::string> names;
    for (const CommandSpec& spec : commands_) {
        if (spec.name.starts_with(prefix)) {
            names.push_back(spec.name);
        }
    }
    return names;
}

}  // namespace lilivy::core
