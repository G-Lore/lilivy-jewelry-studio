// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/command_line.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <expected>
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

/// `words` as "a, b or c".
std::string listed(std::span<const std::string> words) {
    std::string result;
    for (std::size_t index = 0; index < words.size(); ++index) {
        if (index > 0) {
            result += index + 1 == words.size() ? " or " : ", ";
        }
        result += words[index];
    }
    return result;
}

/// How `spec` is typed: `box <x> <y> <z>`.
std::string usage(const CommandSpec& spec) {
    return std::accumulate(spec.arguments.begin(), spec.arguments.end(), spec.name,
                           [](std::string text, const ArgumentSpec& argument) {
                               return std::move(text) + " <" + argument.name + ">";
                           });
}

std::unexpected<CommandError> error_at(std::size_t column, std::string message) {
    return std::unexpected(CommandError{.column = column, .message = std::move(message)});
}

/// `token` as a length in millimetres.
std::expected<Millimetres, CommandError> to_length(const Token& token,
                                                   const ArgumentSpec& argument) {
    if (token.kind != TokenKind::Number) {
        return error_at(token.column,
                        "<" + argument.name + "> must be a length, not '" + token.text + "'");
    }
    const char* const end = std::to_address(token.text.end());
    double value = 0.0;
    const auto [rest, error] = std::from_chars(token.text.data(), end, value);
    if (error != std::errc{}) {
        return error_at(token.column,
                        "<" + argument.name + "> is not a usable length: '" + token.text + "'");
    }
    const std::string_view unit(rest, end);
    if (!unit.empty() && lowered(unit) != "mm") {
        return error_at(token.column, "Unknown unit '" + std::string(unit) + "' in '" + token.text +
                                          "': lengths are in mm");
    }
    return Millimetres{value};
}

/// The word of `options` that `token` names: the one it spells out, or else
/// the only one it begins (ignoring ASCII case). `matched` is the command's
/// name so far, empty for the first word.
std::expected<std::string, CommandError> choose(const Token& token,
                                                std::span<const std::string> options,
                                                const std::string& matched) {
    if (token.kind != TokenKind::Word) {
        return error_at(token.column,
                        matched.empty()
                            ? "Expected a command, not '" + token.text + "'"
                            : "Expected " + listed(options) + " after '" + matched + "'");
    }
    std::string typed = lowered(token.text);
    if (std::ranges::contains(options, typed)) {
        return typed;
    }
    std::vector<std::string> matches;
    std::ranges::copy_if(options, std::back_inserter(matches),
                         [&typed](const std::string& option) { return option.starts_with(typed); });
    if (matches.empty()) {
        return error_at(token.column, matched.empty() ? "Unknown command '" + token.text + "'"
                                                      : "'" + matched + "' has no '" + token.text +
                                                            "': expected " + listed(options));
    }
    if (matches.size() > 1) {
        return error_at(token.column, "'" + token.text + "' is ambiguous: " + listed(matches));
    }
    return matches.front();
}

/// `spec` with the arguments `given`, each converted to its kind.
/// `end_column` is where a missing argument is reported.
std::expected<ParsedCommand, CommandError> arguments_of(const CommandSpec& spec,
                                                        std::span<const Token> given,
                                                        std::size_t end_column) {
    if (given.size() < spec.arguments.size()) {
        return error_at(end_column, "Missing <" + spec.arguments.at(given.size()).name +
                                        ">; usage: " + usage(spec));
    }
    if (given.size() > spec.arguments.size()) {
        return error_at(given[spec.arguments.size()].column,
                        "Too many arguments; usage: " + usage(spec));
    }
    ParsedCommand parsed{.handler = spec.handler, .name = spec.name, .arguments = {}};
    for (const auto& [token, argument] : std::views::zip(given, spec.arguments)) {
        switch (argument.kind) {
            case ArgumentKind::Length: {
                const auto length = to_length(token, argument);
                if (!length) {
                    return std::unexpected(length.error());
                }
                parsed.arguments.push_back(Argument{.value = *length, .column = token.column});
                break;
            }
            case ArgumentKind::Text:
                parsed.arguments.push_back(Argument{.value = token.text, .column = token.column});
                break;
        }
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

std::expected<std::vector<Token>, CommandError> tokenize(std::string_view line) {
    std::vector<Token> tokens;
    std::size_t at = line.find_first_not_of(kSpaces);
    while (at != std::string_view::npos) {
        const std::size_t column = column_of(line, at);
        std::size_t end = 0;
        if (line.substr(at).starts_with('"')) {
            const std::size_t close = line.find('"', at + 1);
            if (close == std::string_view::npos) {
                return error_at(column, "This quote is never closed");
            }
            end = close + 1;
            if (end < line.size() &&
                kSpaces.find(line.substr(end).front()) == std::string_view::npos) {
                return error_at(column_of(line, end), "Expected a space after the closing quote");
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

std::expected<ParsedCommand, CommandError> CommandRegistry::parse(std::string_view line) const {
    const auto tokens = tokenize(line);
    if (!tokens) {
        return std::unexpected(tokens.error());
    }
    if (tokens->empty()) {
        return error_at(1, "Type a command");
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
            return error_at(end_column(line), "'" + matched + "' needs one of " + listed(options));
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
                        end_column(line));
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
