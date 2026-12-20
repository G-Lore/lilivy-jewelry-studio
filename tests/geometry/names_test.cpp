// SPDX-License-Identifier: GPL-3.0-or-later
#include "names.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <string>
#include <string_view>

#include "lilivy/geometry/native.hpp"

namespace lilivy::geometry::detail {
namespace {

// U+FFFD, the character an invalid sequence becomes.
constexpr std::string_view kReplacement = "\xEF\xBF\xBD";

TEST(CleanName, KeepsAValidName) {
    EXPECT_EQ(clean_name("Shank"), "Shank");
    // Two- and three-byte characters, and a four-byte one (U+1F48D, a ring).
    EXPECT_EQ(clean_name("Anillo \xC3\xB1 \xE2\x9C\x93 \xF0\x9F\x92\x8D"),
              "Anillo \xC3\xB1 \xE2\x9C\x93 \xF0\x9F\x92\x8D");
    EXPECT_EQ(clean_name(""), "");
}

TEST(CleanName, DropsControlAndBidirectionalCharacters) {
    // C0 (a tab, a new line), DEL and C1 (U+0085).
    EXPECT_EQ(clean_name("a\tb\nc\x7F"
                         "d\xC2\x85"
                         "e"),
              "abcde");
    // U+202E RIGHT-TO-LEFT OVERRIDE would make "ring.exe" read otherwise in
    // a list; U+2066 is an isolate.
    EXPECT_EQ(clean_name("gnir\xE2\x80\xAE"
                         "exe.\xE2\x81\xA6"),
              "gnirexe.");
    EXPECT_EQ(clean_name("\xE2\x80\xAE\n"), "");
}

TEST(CleanName, ReplacesWhatIsNotUtf8) {
    // A byte that starts nothing.
    EXPECT_EQ(clean_name("a\xFF"
                         "b"),
              std::string{"a"} + std::string{kReplacement} + "b");
    // A lead cut short, at the end and before another character.
    EXPECT_EQ(clean_name("a\xE2\x82"), std::string{"a"} + std::string{kReplacement});
    EXPECT_EQ(clean_name("\xE2\x82"
                         "b"),
              std::string{kReplacement} + "b");
    // Well-formed sequences that name no character, each one replacement:
    // an overlong NUL, a lone surrogate (U+D800, which a STEP file can
    // spell out) and a code past U+10FFFF.
    EXPECT_EQ(clean_name("\xC0\x80"), kReplacement);
    EXPECT_EQ(clean_name("\xED\xA0\x80"), kReplacement);
    EXPECT_EQ(clean_name("\xF4\x90\x80\x80"), kReplacement);
}

TEST(CleanName, CutsALongNameBetweenCharacters) {
    EXPECT_EQ(clean_name(std::string(kNativeNameCap + 10, 'a')), std::string(kNativeNameCap, 'a'));
    // A two-byte character that would end one byte past the cap is left out
    // whole, never split.
    const std::string almost(kNativeNameCap - 1, 'a');
    EXPECT_EQ(clean_name(almost + "\xC3\xB1"), almost);
    EXPECT_EQ(clean_name(almost + "b\xC3\xB1"), almost + "b");
}

TEST(CleanName, GivesWhatADocumentTakes) {
    const std::array<std::string_view, 6> names{"plain",         "\xFF\xFE", "\xE2\x80\xAE",
                                                "a\xED\xA0\x80", "\x01\x02", "\xF0\x9F\x92"};
    for (const std::string_view name : names) {
        EXPECT_FALSE(name_refusal(clean_name(name)).has_value()) << name;
    }
    const std::string long_name(2 * kNativeNameCap, '\xFF');
    EXPECT_FALSE(name_refusal(clean_name(long_name)).has_value());
}

TEST(NameRefusal, RefusesWhatADocumentCannotHold) {
    EXPECT_FALSE(name_refusal("Shank").has_value());
    EXPECT_TRUE(name_refusal("a\xFF").has_value());
    EXPECT_TRUE(name_refusal("a\xE2\x82").has_value());
    EXPECT_TRUE(name_refusal("\xED\xA0\x80").has_value());
    EXPECT_TRUE(name_refusal("\xE2\x80\xAE").has_value());
    EXPECT_TRUE(name_refusal(std::string(kNativeNameCap + 1, 'a')).has_value());
    EXPECT_FALSE(name_refusal(std::string(kNativeNameCap, 'a')).has_value());
}

}  // namespace
}  // namespace lilivy::geometry::detail
