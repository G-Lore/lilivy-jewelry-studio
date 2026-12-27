// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/message.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace lilivy::core {
namespace {

/// A translation to the texts of `table`, and of no other.
Message::Translate from(std::map<std::string, std::string> table) {
    return [table = std::move(table)](const char* english) {
        const auto found = table.find(english);
        return found == table.end() ? std::string{english} : found->second;
    };
}

TEST(Message, SaysItsTextWithItsValuesInTheirPlaces) {
    EXPECT_EQ(Message{phrase("Message", "the union is empty")}.text(), "the union is empty");
    EXPECT_EQ((Message{marked("Message", "%2 after %1, %1"), "one", "two"}.text()),
              "two after one, one");
}

// As std::format wrote them, so that no number of an error changes.
TEST(Message, WritesNumbersAsShortAsTheyReadBack) {
    const Message message{marked("Message", "%1, %2, %3, %4"), std::uint64_t{18446744073709551615U},
                          -3, 0.1, 40.0};
    EXPECT_EQ(message.text(), "18446744073709551615, -3, 0.1, 40");
}

TEST(Message, KeepsAPercentSignThatIsNoPlace) {
    EXPECT_EQ((Message{marked("Message", "at most %1 %, 5%%, %n, 100%"), 10}.text()),
              "at most 10 %, 5%%, %n, 100%");
}

TEST(Message, LeavesAPlaceInAValueAlone) {
    EXPECT_EQ((Message{marked("Message", "'%1' and '%2'"), "%2", "%1"}.text()), "'%2' and '%1'");
    EXPECT_EQ(Message::verbatim("100%1").text(), "100%1");
}

TEST(Message, SaysAMessageInAMessage) {
    const Message deepest{marked("Message", "%1 of %2"), "side", phrase("Message", "the box")};
    const Message middle{marked("Message", "%1 and %2"), deepest, deepest};
    const Message whole{marked("Message", "%1: %2, %3, %4"), "a.stl", middle, 7, deepest};
    EXPECT_EQ(whole.text(), "a.stl: side of the box and side of the box, 7, side of the box");
}

TEST(Message, IsTranslatedPartByPart) {
    const Message whole{marked("Message", "%1 must be %2, not %3"), phrase("Message", "the radius"),
                        Message{marked("Message", "at least %1 mm"), 0.5}, "the radius"};
    // The values where the translation wants them, and the last of them, a
    // name that happens to read like a text, as it is.
    EXPECT_EQ(whole.text(from({{"%1 must be %2, not %3", "%3 no: %1, %2"},
                               {"the radius", "el radio"},
                               {"at least %1 mm", "%1 mm o más"}})),
              "the radius no: el radio, 0.5 mm o más");
}

TEST(Message, KeepsThePlaceOfAValueItDoesNotHave) {
    const Message message{marked("Message", "just %1"), "one"};
    EXPECT_EQ(message.text(from({{"just %1", "%1, %2"}})), "one, %2");
}

TEST(Message, NeverTranslatesAVerbatimText) {
    std::vector<std::string> asked;
    const Message message{marked("Message", "it failed: %1"), Message::verbatim("no memory")};
    const std::string said = message.text([&asked](const char* english) {
        asked.emplace_back(english);
        return std::string{english};
    });
    EXPECT_EQ(said, "it failed: no memory");
    EXPECT_EQ(asked, std::vector<std::string>{"it failed: %1"});
}

TEST(Message, IsEmptyUntilItSaysSomething) {
    EXPECT_TRUE(Message{}.empty());
    EXPECT_EQ(Message{}.text(), "");
    EXPECT_FALSE(Message::verbatim("").empty());
    EXPECT_FALSE(Message{phrase("Message", "face")}.empty());
}

TEST(Message, EqualsOneThatReadsTheSame) {
    const Message one{marked("Message", "%1 cut"), 1};
    EXPECT_EQ(one, Message::verbatim("1 cut"));
    EXPECT_NE(one, (Message{marked("Message", "%1 cut"), 2}));
}

TEST(Message, TakesNoCharacterOrTruthValue) {
    static_assert(std::is_constructible_v<Message, TextFor<1>, int>);
    static_assert(std::is_constructible_v<Message, TextFor<1>, std::string>);
    static_assert(!std::is_constructible_v<Message, TextFor<1>, bool>);
    static_assert(!std::is_constructible_v<Message, TextFor<1>, char>);
}

}  // namespace
}  // namespace lilivy::core
