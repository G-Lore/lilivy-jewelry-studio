// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/command_line.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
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
    ASSERT_TRUE(tokens) << tokens.error().message.text();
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
              std::unexpected(CommandError{
                  .column = 11, .message = Message::verbatim("This quote is never closed")}));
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
    ASSERT_TRUE(bare) << bare.error().message.text();
    ASSERT_TRUE(suffixed) << suffixed.error().message.text();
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
    EXPECT_NE(parsed.error().message.text().find("'cm'"), std::string::npos)
        << parsed.error().message.text();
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
    EXPECT_EQ(parsed.error().message.text(), "Unknown command 'sphere'");
}

TEST(CommandLine, AnUnknownSubcommandIsReportedWhereItIs) {
    const auto parsed = make_registry().parse("layer delete Metal");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().column, 7U);
    EXPECT_EQ(parsed.error().message.text(), "'layer' has no 'delete': expected new or current");
}

TEST(CommandLine, AnAmbiguousPrefixListsTheCandidates) {
    const auto parsed = make_registry().parse("re");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().column, 1U);
    EXPECT_EQ(parsed.error().message.text(), "'re' is ambiguous: redo or rename");
}

TEST(CommandLine, AUniquePrefixResolves) {
    const CommandRegistry registry = make_registry();
    const auto redo = registry.parse("red");
    ASSERT_TRUE(redo) << redo.error().message.text();
    EXPECT_EQ(redo->handler, kRedo);
    EXPECT_EQ(redo->name, "redo");

    const auto zoom = registry.parse("Z E");
    ASSERT_TRUE(zoom) << zoom.error().message.text();
    EXPECT_EQ(zoom->handler, kZoomExtents);

    const auto current = registry.parse("l c Metal");
    ASSERT_TRUE(current) << current.error().message.text();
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
    ASSERT_TRUE(parsed) << parsed.error().message.text();
    EXPECT_EQ(parsed->handler, HandlerId{0});
}

TEST(CommandLine, TooFewArgumentsAreReportedAtTheEnd) {
    const auto parsed = make_registry().parse("box 10 10");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().column, 10U);
    EXPECT_EQ(parsed.error().message.text(), "Missing <z>; usage: box <x> <y> <z>");
}

TEST(CommandLine, TooManyArgumentsAreReportedAtTheFirstExtraOne) {
    const CommandRegistry registry = make_registry();
    const auto box = registry.parse("box 1 2 3 4");
    ASSERT_FALSE(box);
    EXPECT_EQ(box.error().column, 11U);
    EXPECT_EQ(box.error().message.text(), "Too many arguments; usage: box <x> <y> <z>");
    const auto zoom = registry.parse("zoom extents now");
    ASSERT_FALSE(zoom);
    EXPECT_EQ(zoom.error().column, 14U);
}

TEST(CommandLine, AnIncompleteNameListsWhatCanFollow) {
    const auto parsed = make_registry().parse("layer");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().column, 6U);
    EXPECT_EQ(parsed.error().message.text(), "'layer' needs one of new or current");
}

TEST(CommandLine, AnEmptyLineIsRejected) {
    EXPECT_FALSE(make_registry().parse(""));
    EXPECT_FALSE(make_registry().parse("   "));
}

TEST(CommandLine, AQuotedNameMayHoldSpaces) {
    const auto parsed = make_registry().parse("layer new \"Side stones\"");
    ASSERT_TRUE(parsed) << parsed.error().message.text();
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

constexpr HandlerId kCircle{0};
constexpr HandlerId kPolyline{1};
constexpr HandlerId kArray{2};

/// Commands that take points and counts: a circle's centre, a polyline's
/// points (one or more) and an array's count.
CommandRegistry make_point_registry() {
    CommandRegistry registry;
    const std::vector<CommandSpec> specs{
        {.name = "circle",
         .arguments = {{.name = "centre", .kind = ArgumentKind::Point},
                       {.name = "radius", .kind = ArgumentKind::Length}},
         .handler = kCircle},
        {.name = "polyline",
         .arguments = {{.name = "point", .kind = ArgumentKind::Point, .repeats = true}},
         .handler = kPolyline},
        {.name = "array",
         .arguments = {{.name = "count", .kind = ArgumentKind::Count}},
         .handler = kArray},
    };
    for (const CommandSpec& spec : specs) {
        if (!registry.add(spec)) {
            ADD_FAILURE() << "Cannot register " << spec.name;
        }
    }
    return registry;
}

/// The point `line` gives `circle` as its centre; fails the test if it
/// gives none.
Point3 centre_of(std::string_view line) {
    const auto parsed = make_point_registry().parse(line);
    EXPECT_TRUE(parsed) << line << ": " << parsed.error().message.text();
    if (!parsed) {
        return Point3{.x = std::nan(""), .y = std::nan(""), .z = std::nan("")};
    }
    EXPECT_EQ(parsed->arguments.front().column, 8U);
    return std::get<Point3>(parsed->arguments.front().value);
}

void expect_point(const Point3& actual, double x, double y, double z) {
    EXPECT_EQ(actual.x, x);
    EXPECT_EQ(actual.y, y);
    EXPECT_EQ(actual.z, z);
}

/// The column `line` is rejected at; fails the test if it is accepted.
std::size_t rejected_at(const CommandRegistry& registry, std::string_view line) {
    const auto parsed = registry.parse(line);
    EXPECT_FALSE(parsed) << line << " was accepted";
    return parsed ? 0 : parsed.error().column;
}

TEST(CommandLine, APointHasTwoOrThreeCoordinatesEachWithAnOptionalMm) {
    expect_point(centre_of("circle 1,2,3 5"), 1.0, 2.0, 3.0);
    expect_point(centre_of("circle 1,2 5"), 1.0, 2.0, 0.0);
    expect_point(centre_of("circle 1mm,2,3MM 5"), 1.0, 2.0, 3.0);
    expect_point(centre_of("circle -1.5,.5,-0 5"), -1.5, 0.5, -0.0);
}

// "circle " is seven columns: the point starts at column 8.
TEST(CommandLine, AMalformedCoordinateIsReportedAtItsOwnColumn) {
    const CommandRegistry registry = make_point_registry();
    EXPECT_EQ(rejected_at(registry, "circle 1,,3 5"), 10U);
    EXPECT_EQ(rejected_at(registry, "circle 1,2,3,4 5"), 14U);
    EXPECT_EQ(rejected_at(registry, "circle 1,a 5"), 10U);
    EXPECT_EQ(rejected_at(registry, "circle 1,2cm 5"), 10U);
    EXPECT_EQ(rejected_at(registry, "circle 1,inf 5"), 10U);
    EXPECT_EQ(rejected_at(registry, "circle 1,2, 5"), 12U);
    const auto stray = registry.parse("circle 1,2,3, 5");
    ASSERT_FALSE(stray);
    EXPECT_EQ(stray.error().column, 14U);
    EXPECT_EQ(stray.error().message.text(), "A coordinate is missing in '1,2,3,'");
}

TEST(CommandLine, APointMustBeANumberWithACoordinateAfterAComma) {
    const CommandRegistry registry = make_point_registry();
    EXPECT_EQ(rejected_at(registry, "circle a,2 5"), 8U);
    EXPECT_EQ(rejected_at(registry, "circle 5 5"), 8U);
    EXPECT_EQ(rejected_at(registry, "circle \"1,2\" 5"), 8U);
    const auto parsed = registry.parse("circle 5 5");
    ASSERT_FALSE(parsed);
    EXPECT_EQ(parsed.error().message.text(), "<centre> must be a point x,y or x,y,z, not '5'");
}

TEST(CommandLine, ACountIsAWholeNumberAboveZero) {
    const CommandRegistry registry = make_point_registry();
    const auto parsed = registry.parse("array 12");
    ASSERT_TRUE(parsed) << parsed.error().message.text();
    EXPECT_EQ(std::get<std::uint32_t>(parsed->arguments.front().value), 12U);
    for (const std::string_view line :
         {"array 0", "array -1", "array 2.5", "array 3mm", "array three", "array 99999999999"}) {
        EXPECT_EQ(rejected_at(registry, line), 7U) << line;
    }
}

TEST(CommandLine, ARepeatingArgumentTakesEveryTokenLeft) {
    const CommandRegistry registry = make_point_registry();
    const auto parsed = registry.parse("polyline 0,0 1,0 1,1,2");
    ASSERT_TRUE(parsed) << parsed.error().message.text();
    EXPECT_EQ(parsed->handler, kPolyline);
    ASSERT_EQ(parsed->arguments.size(), 3U);
    expect_point(std::get<Point3>(parsed->arguments.at(2).value), 1.0, 1.0, 2.0);
    EXPECT_EQ(parsed->arguments.at(2).column, 18U);

    EXPECT_EQ(rejected_at(registry, "polyline 0,0 x 1,1"), 14U);
    const auto none = registry.parse("polyline");
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().message.text(), "Missing <point>; usage: polyline <point>...");
}

TEST(CommandRegistry, OnlyTheLastArgumentMayRepeat) {
    CommandRegistry registry;
    const CommandSpec spec{
        .name = "curve",
        .arguments = {{.name = "point", .kind = ArgumentKind::Point, .repeats = true},
                      {.name = "count", .kind = ArgumentKind::Count}},
        .handler = HandlerId{0}};
    EXPECT_EQ(registry.add(spec), std::unexpected(RegistryError::MisplacedRepeat));
    EXPECT_TRUE(registry.commands().empty());
}

TEST(CommandRegistry, CompletesTheNamesATypedPrefixBegins) {
    const CommandRegistry registry = make_registry();
    EXPECT_EQ(registry.completions("re"), (std::vector<std::string>{"redo", "rename"}));
    EXPECT_EQ(registry.completions("LAYER C"), (std::vector<std::string>{"layer current"}));
    EXPECT_TRUE(registry.completions("x").empty());
    EXPECT_EQ(registry.completions("").size(), registry.commands().size());
}

// A line that stops short gives the arguments typed so far, each checked,
// and the command they belong to.
TEST(CommandLine, ParseLeadingTakesALineThatStopsShort) {
    const CommandRegistry registry = make_point_registry();
    const auto bare = registry.parse_leading("circle");
    ASSERT_TRUE(bare) << bare.error().message.text();
    EXPECT_EQ(bare->handler, kCircle);
    EXPECT_TRUE(bare->arguments.empty());

    const auto centre = registry.parse_leading("c 1,2");
    ASSERT_TRUE(centre) << centre.error().message.text();
    ASSERT_EQ(centre->arguments.size(), 1U);
    expect_point(std::get<Point3>(centre->arguments.front().value), 1.0, 2.0, 0.0);

    const auto none = registry.parse_leading("polyline");
    ASSERT_TRUE(none) << none.error().message.text();
    EXPECT_TRUE(none->arguments.empty());

    const auto bad = registry.parse_leading("circle x");
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().column, 8U);
    const auto many = registry.parse_leading("circle 1,2 3 4");
    ASSERT_FALSE(many);
    EXPECT_EQ(many.error().column, 14U);
    // A command's name must still be whole.
    EXPECT_FALSE(make_registry().parse_leading("layer"));
}

TEST(CommandRegistry, FindsTheCommandAHandlerRuns) {
    const CommandRegistry registry = make_registry();
    const auto spec = registry.spec_of(kLayerNew);
    ASSERT_TRUE(spec.has_value());
    EXPECT_EQ(spec->get().name, "layer new");
    EXPECT_FALSE(registry.spec_of(HandlerId{99}).has_value());
}

// The answer to a prompt is one argument of its kind, with its columns
// counted from the start of the answer.
TEST(ParseArgument, TakesOneTokenOfTheArgumentsKind) {
    const ArgumentSpec centre{.name = "centre", .kind = ArgumentKind::Point};
    const auto point = parse_argument("  3,4,5", centre);
    ASSERT_TRUE(point) << point.error().message.text();
    expect_point(std::get<Point3>(point->value), 3.0, 4.0, 5.0);
    EXPECT_EQ(point->column, 3U);

    const auto radius = parse_argument("2mm", {.name = "radius", .kind = ArgumentKind::Length});
    ASSERT_TRUE(radius) << radius.error().message.text();
    EXPECT_EQ(std::get<Millimetres>(radius->value).value(), 2.0);

    const auto wrong = parse_argument("3,x", centre);
    ASSERT_FALSE(wrong);
    EXPECT_EQ(wrong.error().column, 3U);
    const auto empty = parse_argument("  ", centre);
    ASSERT_FALSE(empty);
    EXPECT_EQ(empty.error().message.text(), "Missing <centre>");
    const auto two = parse_argument("1,1 2,2", centre);
    ASSERT_FALSE(two);
    EXPECT_EQ(two.error().column, 5U);
}

constexpr HandlerId kRotate{0};
constexpr HandlerId kScale{1};

/// `rotate <angle> [<axis point>] [<axis direction>]` and `scale <factor>`.
CommandRegistry make_transform_registry() {
    CommandRegistry registry;
    const std::vector<CommandSpec> specs{
        {.name = "rotate",
         .arguments = {{.name = "angle", .kind = ArgumentKind::Angle},
                       {.name = "axis point", .kind = ArgumentKind::Point, .optional = true},
                       {.name = "axis direction", .kind = ArgumentKind::Point, .optional = true}},
         .handler = kRotate},
        {.name = "scale",
         .arguments = {{.name = "factor", .kind = ArgumentKind::Number}},
         .handler = kScale},
    };
    for (const CommandSpec& spec : specs) {
        if (!registry.add(spec)) {
            ADD_FAILURE() << "cannot register " << spec.name;
        }
    }
    return registry;
}

TEST(CommandLine, AnAngleIsInDegreesWithAnOptionalSuffix) {
    const CommandRegistry registry = make_transform_registry();
    for (const auto& [line, expected] : std::initializer_list<std::pair<std::string_view, double>>{
             {"rotate 90", 90.0}, {"rotate -45.5deg", -45.5}, {"rotate 30DEG", 30.0}}) {
        const auto parsed = registry.parse(line);
        ASSERT_TRUE(parsed) << line << ": " << parsed.error().message.text();
        EXPECT_DOUBLE_EQ(std::get<Degrees>(parsed->arguments.front().value).value(), expected)
            << line;
    }
    for (const std::string_view line : {"rotate 90mm", "rotate quarter", "rotate 9e999"}) {
        EXPECT_EQ(rejected_at(registry, line), 8U) << line;
    }
    const auto unit = registry.parse("rotate 90rad");
    ASSERT_FALSE(unit);
    EXPECT_EQ(unit.error().message.text(), "Unknown unit 'rad' in '90rad': angles are in deg");
    const auto point = registry.parse("rotate 1,0,0");
    ASSERT_FALSE(point);
    EXPECT_EQ(point.error().message.text(), "<angle> must be an angle in degrees, not '1,0,0'");
}

TEST(CommandLine, ANumberHasNoUnit) {
    const CommandRegistry registry = make_transform_registry();
    const auto parsed = registry.parse("scale 2.5");
    ASSERT_TRUE(parsed) << parsed.error().message.text();
    EXPECT_DOUBLE_EQ(std::get<double>(parsed->arguments.front().value), 2.5);
    for (const std::string_view line : {"scale 2mm", "scale two", "scale nan"}) {
        EXPECT_EQ(rejected_at(registry, line), 7U) << line;
    }
    const auto point = registry.parse("scale 2,2");
    ASSERT_FALSE(point);
    EXPECT_EQ(point.error().message.text(), "<factor> must be a number, not '2,2'");
}

// Optional arguments at the end may be left out, from any one on; a
// required one may not, and the usage marks which are which.
TEST(CommandLine, OptionalArgumentsMayBeLeftOut) {
    const CommandRegistry registry = make_transform_registry();
    for (const auto& [line, count] :
         std::initializer_list<std::pair<std::string_view, std::size_t>>{
             {"rotate 90", 1}, {"rotate 90 1,2", 2}, {"rotate 90 1,2 0,0,1", 3}}) {
        const auto parsed = registry.parse(line);
        ASSERT_TRUE(parsed) << line << ": " << parsed.error().message.text();
        EXPECT_EQ(parsed->arguments.size(), count) << line;
    }
    const auto none = registry.parse("rotate");
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().message.text(),
              "Missing <angle>; usage: rotate <angle> [<axis point>] [<axis direction>]");
    EXPECT_EQ(rejected_at(registry, "rotate 90 1,2 0,0,1 5"), 21U);
}

TEST(CommandRegistry, ARepeatingArgumentIsGivenItsLeast) {
    CommandRegistry registry;
    const std::vector<ArgumentSpec> arguments{
        {.name = "radius", .kind = ArgumentKind::Length},
        {.name = "point", .kind = ArgumentKind::Point, .repeats = true, .least = 2}};
    ASSERT_TRUE(registry.add({.name = "pipe", .arguments = arguments, .handler = HandlerId{0}})
                    .has_value());
    EXPECT_EQ(fewest_arguments(arguments), 3U);
    EXPECT_EQ(fewest_arguments({}), 0U);

    const auto one = registry.parse("pipe 1 0,0");
    ASSERT_FALSE(one.has_value());
    EXPECT_EQ(one.error().message.text(), "Missing <point>; usage: pipe <radius> <point>...");
    EXPECT_EQ(one.error().column, 11U);
    EXPECT_TRUE(registry.parse("pipe 1 0,0 1,0").has_value());
    EXPECT_TRUE(registry.parse("pipe 1 0,0 1,0 2,0").has_value());
    // What is missing is left for the caller to ask for.
    const auto leading = registry.parse_leading("pipe 1 0,0");
    ASSERT_TRUE(leading.has_value());
    EXPECT_EQ(leading->arguments.size(), 2U);
}

TEST(CommandRegistry, OptionalArgumentsComeLastAndDoNotRepeat) {
    CommandRegistry registry;
    const CommandSpec before{
        .name = "spin",
        .arguments = {{.name = "angle", .kind = ArgumentKind::Angle, .optional = true},
                      {.name = "count", .kind = ArgumentKind::Count}},
        .handler = HandlerId{0}};
    EXPECT_EQ(registry.add(before), std::unexpected(RegistryError::MisplacedOptional));
    const CommandSpec repeating{.name = "spin",
                                .arguments = {{.name = "point",
                                               .kind = ArgumentKind::Point,
                                               .repeats = true,
                                               .optional = true}},
                                .handler = HandlerId{0}};
    EXPECT_EQ(registry.add(repeating), std::unexpected(RegistryError::MisplacedOptional));
    EXPECT_TRUE(registry.commands().empty());
}

}  // namespace
}  // namespace lilivy::core
