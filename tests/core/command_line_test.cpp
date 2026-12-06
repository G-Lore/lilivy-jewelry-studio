// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/command_line.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <expected>
#include <string>
#include <variant>
#include <vector>

#include "lilivy/core/units.hpp"

namespace lilivy::core {
namespace {

constexpr HandlerId kBox{0};
constexpr HandlerId kRedo{1};
constexpr HandlerId kRename{2};
constexpr HandlerId kLayerNew{3};
constexpr HandlerId kLayerCurrent{4};
constexpr HandlerId kZoomExtents{5};

const ArgumentSpec kName{.name = "name", .kind = ArgumentKind::Text};

/// The application's commands, and `rename`, which shares a prefix with
/// `redo`.
CommandRegistry make_registry() {
    CommandRegistry registry;
    const std::vector<CommandSpec> specs{
        {.name = "box",
         .arguments = {{.name = "x", .kind = ArgumentKind::Length},
                       {.name = "y", .kind = ArgumentKind::Length},
                       {.name = "z", .kind = ArgumentKind::Length}},
         .handler = kBox},
        {.name = "redo", .arguments = {}, .handler = kRedo},
        {.name = "rename", .arguments = {kName}, .handler = kRename},
        {.name = "layer new", .arguments = {kName}, .handler = kLayerNew},
        {.name = "layer current", .arguments = {kName}, .handler = kLayerCurrent},
        {.name = "zoom extents", .arguments = {}, .handler = kZoomExtents},
    };
    for (const CommandSpec& spec : specs) {
        if (!registry.add(spec)) {
            ADD_FAILURE() << "Cannot register " << spec.name;
        }
    }
    return registry;
}

/// The lengths of `command`'s arguments, in millimetres; NaN for one that
/// is not a length.
std::vector<double> lengths(const ParsedCommand& command) {
    std::vector<double> values;
    for (const Argument& argument : command.arguments) {
        const auto* length = std::get_if<Millimetres>(&argument.value);
        values.push_back(length != nullptr ? length->value() : std::nan(""));
    }
    return values;
}

TEST(Tokenize, SplitsWordsNumbersAndQuotedStringsWithTheirColumns) {
    const auto tokens = tokenize("  layer new \"Side stones\" 1.5mm\t-2");
    ASSERT_TRUE(tokens) << tokens.error().message;
    const std::vector<Token> expected{
        {.kind = TokenKind::Word, .text = "layer", .column = 3},
        {.kind = TokenKind::Word, .text = "new", .column = 9},
        {.kind = TokenKind::Quoted, .text = "Side stones", .column = 13},
        {.kind = TokenKind::Number, .text = "1.5mm", .column = 27},
        {.kind = TokenKind::Number, .text = "-2", .column = 33},
    };
    EXPECT_EQ(*tokens, expected);
}

TEST(Tokenize, CountsColumnsInCharactersNotBytes) {
    // "é" is two bytes in UTF-8 and one column.
    const auto tokens = tokenize("layer new Pavé 2");
    ASSERT_TRUE(tokens);
    ASSERT_EQ(tokens->size(), 4U);
    EXPECT_EQ(tokens->at(3).column, 16U);
}

TEST(Tokenize, RejectsAnUnclosedQuoteAtItsOpening) {
    EXPECT_EQ(tokenize("layer new \"Side stones"),
              std::unexpected(CommandError{.column = 11, .message = "This quote is never closed"}));
}

TEST(Tokenize, RejectsTextStuckToAClosingQuote) {
    const auto tokens = tokenize("layer new \"Side\"stones");
    ASSERT_FALSE(tokens);
    EXPECT_EQ(tokens.error().column, 17U);
}

TEST(CommandLine, NumbersWithAndWithoutMmParseTheSame) {
    const CommandRegistry registry = make_registry();
    const auto bare = registry.parse("box 10 20 5");
    const auto suffixed = registry.parse("box 10mm 20MM 5mm");
    ASSERT_TRUE(bare) << bare.error().message;
    ASSERT_TRUE(suffixed) << suffixed.error().message;
    EXPECT_EQ(bare->handler, kBox);
    EXPECT_EQ(suffixed->handler, kBox);
    const std::vector<double> expected{10.0, 20.0, 5.0};
    EXPECT_EQ(lengths(*bare), expected);
    EXPECT_EQ(lengths(*suffixed), expected);
}

TEST(CommandLine, OtherUnitsAreRejectedAtTheStartOfTheirNumber) {
    const auto parsed = make_registry().parse("box 10cm 1 1");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().column, 5U);
    EXPECT_NE(parsed.error().message.find("'cm'"), std::string::npos) << parsed.error().message;
}

TEST(CommandLine, ALengthMustBeANumber) {
    const CommandRegistry registry = make_registry();
    const auto word = registry.parse("box 1 ten 1");
    ASSERT_FALSE(word);
    EXPECT_EQ(word.error().column, 7U);
    const auto quoted = registry.parse("box 1 1 \"1\"");
    ASSERT_FALSE(quoted);
    EXPECT_EQ(quoted.error().column, 9U);
}

TEST(CommandLine, AnUnknownCommandIsReportedAtColumnOne) {
    const auto parsed = make_registry().parse("sphere 3");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().column, 1U);
    EXPECT_EQ(parsed.error().message, "Unknown command 'sphere'");
}

TEST(CommandLine, AnUnknownSubcommandIsReportedWhereItIs) {
    const auto parsed = make_registry().parse("layer delete Metal");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().column, 7U);
    EXPECT_EQ(parsed.error().message, "'layer' has no 'delete': expected new or current");
}

TEST(CommandLine, AnAmbiguousPrefixListsTheCandidates) {
    const auto parsed = make_registry().parse("re");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().column, 1U);
    EXPECT_EQ(parsed.error().message, "'re' is ambiguous: redo or rename");
}

TEST(CommandLine, AUniquePrefixResolves) {
    const CommandRegistry registry = make_registry();
    const auto redo = registry.parse("red");
    ASSERT_TRUE(redo) << redo.error().message;
    EXPECT_EQ(redo->handler, kRedo);
    EXPECT_EQ(redo->name, "redo");

    const auto zoom = registry.parse("Z E");
    ASSERT_TRUE(zoom) << zoom.error().message;
    EXPECT_EQ(zoom->handler, kZoomExtents);

    const auto current = registry.parse("l c Metal");
    ASSERT_TRUE(current) << current.error().message;
    EXPECT_EQ(current->handler, kLayerCurrent);
    ASSERT_EQ(current->arguments.size(), 1U);
    EXPECT_EQ(std::get<std::string>(current->arguments.front().value), "Metal");
    EXPECT_EQ(current->arguments.front().column, 5U);
}

TEST(CommandLine, AWordTypedInFullWinsOverLongerOnes) {
    CommandRegistry registry;
    ASSERT_TRUE(registry.add({.name = "move", .arguments = {}, .handler = HandlerId{0}}));
    ASSERT_TRUE(registry.add({.name = "moveto", .arguments = {}, .handler = HandlerId{1}}));
    const auto parsed = registry.parse("move");
    ASSERT_TRUE(parsed) << parsed.error().message;
    EXPECT_EQ(parsed->handler, HandlerId{0});
}

TEST(CommandLine, TooFewArgumentsAreReportedAtTheEnd) {
    const auto parsed = make_registry().parse("box 10 10");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().column, 10U);
    EXPECT_EQ(parsed.error().message, "Missing <z>; usage: box <x> <y> <z>");
}

TEST(CommandLine, TooManyArgumentsAreReportedAtTheFirstExtraOne) {
    const CommandRegistry registry = make_registry();
    const auto box = registry.parse("box 1 2 3 4");
    ASSERT_FALSE(box);
    EXPECT_EQ(box.error().column, 11U);
    EXPECT_EQ(box.error().message, "Too many arguments; usage: box <x> <y> <z>");
    const auto zoom = registry.parse("zoom extents now");
    ASSERT_FALSE(zoom);
    EXPECT_EQ(zoom.error().column, 14U);
}

TEST(CommandLine, AnIncompleteNameListsWhatCanFollow) {
    const auto parsed = make_registry().parse("layer");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().column, 6U);
    EXPECT_EQ(parsed.error().message, "'layer' needs one of new or current");
}

TEST(CommandLine, AnEmptyLineIsRejected) {
    EXPECT_FALSE(make_registry().parse(""));
    EXPECT_FALSE(make_registry().parse("   "));
}

TEST(CommandLine, AQuotedNameMayHoldSpaces) {
    const auto parsed = make_registry().parse("layer new \"Side stones\"");
    ASSERT_TRUE(parsed) << parsed.error().message;
    ASSERT_EQ(parsed->arguments.size(), 1U);
    EXPECT_EQ(std::get<std::string>(parsed->arguments.front().value), "Side stones");
}

TEST(CommandRegistry, RejectsBadDuplicateAndClashingNames) {
    CommandRegistry registry;
    const auto spec = [](std::string name) {
        return CommandSpec{.name = std::move(name), .arguments = {}, .handler = HandlerId{0}};
    };
    EXPECT_EQ(registry.add(spec("")), std::unexpected(RegistryError::InvalidName));
    EXPECT_EQ(registry.add(spec("Box")), std::unexpected(RegistryError::InvalidName));
    EXPECT_EQ(registry.add(spec("layer  new")), std::unexpected(RegistryError::InvalidName));
    EXPECT_EQ(registry.add(spec("box2")), std::unexpected(RegistryError::InvalidName));
    ASSERT_TRUE(registry.add(spec("layer new")));
    EXPECT_EQ(registry.add(spec("layer new")), std::unexpected(RegistryError::DuplicateName));
    EXPECT_EQ(registry.add(spec("layer")), std::unexpected(RegistryError::NameClash));
    EXPECT_EQ(registry.add(spec("layer new colour")), std::unexpected(RegistryError::NameClash));
    EXPECT_TRUE(registry.add(spec("layer newer")));
    EXPECT_EQ(registry.commands().size(), 2U);
}

TEST(CommandRegistry, CompletesTheNamesATypedPrefixBegins) {
    const CommandRegistry registry = make_registry();
    EXPECT_EQ(registry.completions("re"), (std::vector<std::string>{"redo", "rename"}));
    EXPECT_EQ(registry.completions("LAYER C"), (std::vector<std::string>{"layer current"}));
    EXPECT_TRUE(registry.completions("x").empty());
    EXPECT_EQ(registry.completions("").size(), registry.commands().size());
}

}  // namespace
}  // namespace lilivy::core
