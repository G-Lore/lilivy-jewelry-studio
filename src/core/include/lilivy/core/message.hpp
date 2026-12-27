// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <format>
#include <functional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace lilivy::core {

// The texts a layer without Qt has for the user: its errors, above all. They
// are written in English and marked, so that `lupdate` collects them, and the
// `ui` layer shows them in the user's language (ADR031).

/// The context every marked text has in the translation files.
inline constexpr std::string_view kMessageContext = "Message";

namespace detail {

/// The most values a text has a place for: `%1` to `%9`.
inline constexpr std::size_t kMostPlaces = 9;

/// Which value goes at `at` in `text`, counted from 0, if a place for one
/// (`%1` to `%9`) starts there. Any other `%` is a percent sign.
[[nodiscard]] constexpr std::size_t place_at(std::string_view text, std::size_t at) noexcept {
    const std::string_view here = text.substr(at, 2);
    return here.size() == 2 && here.front() == '%' && here.back() >= '1' && here.back() <= '9'
               ? static_cast<std::size_t>(here.back() - '1')
               : kMostPlaces;
}

// Never defined: a call to one of these, in what must be done as the program
// is compiled, is the compiler's error.
void the_context_is_not_message();
void the_places_do_not_count_from_1();
void the_text_has_not_as_many_places_as_values();

/// How many values `text` has places for, which must be all of `%1` to that
/// number.
[[nodiscard]] consteval std::size_t places_in(std::string_view text) {
    std::array<bool, kMostPlaces> found{};
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (const std::size_t place = place_at(text, at); place < kMostPlaces) {
            found.at(place) = true;
        }
    }
    std::size_t count = 0;
    while (count < kMostPlaces && found.at(count)) {
        ++count;
    }
    for (std::size_t place = count; place < kMostPlaces; ++place) {
        if (found.at(place)) {
            the_places_do_not_count_from_1();
        }
    }
    return count;
}

}  // namespace detail

/// An English text marked for translation, with places for some values. Only
/// `marked` makes one, of a literal.
class MarkedText final {
public:
    [[nodiscard]] constexpr const char* english() const noexcept { return english_; }
    [[nodiscard]] constexpr std::size_t places() const noexcept { return places_; }

private:
    consteval MarkedText(const char* english, std::size_t places)
        : english_{english}, places_{places} {}

    friend consteval MarkedText marked(const char* context, const char* english);

    const char* english_;
    std::size_t places_;
};

/// Marks `english`, a literal, as a text to translate, with `%1` to `%9`
/// where its values go. `lupdate` is told that this is `QT_TRANSLATE_NOOP`
/// by another name (`scripts/check-translations.sh`), so both arguments are
/// literals, and the first is always `"Message"` (`kMessageContext`).
[[nodiscard]] consteval MarkedText marked(const char* context, const char* english) {
    if (context != kMessageContext) {
        detail::the_context_is_not_message();
    }
    return {english, detail::places_in(english)};
}

/// A marked text with places for `Values` values, no more and no fewer:
/// anything else does not compile.
template <std::size_t Values>
class TextFor final {
public:
    // Implicit, so that a function takes `marked("Message", "…")` as it is.
    // cppcheck does not read the `explicit(false)` that says so.
    // cppcheck-suppress noExplicitConstructor
    explicit(false) consteval TextFor(MarkedText text) : english_{text.english()} {
        if (text.places() != Values) {
            detail::the_text_has_not_as_many_places_as_values();
        }
    }

    [[nodiscard]] constexpr const char* english() const noexcept { return english_; }

private:
    const char* english_;
};

/// Marks a text with no values, as `marked` does: one that is a value of
/// another ("the radius"), or one of several to choose from.
[[nodiscard]] consteval TextFor<0> phrase(const char* context, const char* english) {
    return marked(context, english);
}

/// A whole number, which neither a `bool` nor a character is.
template <typename Value>
concept WholeNumber =
    std::integral<Value> && !std::same_as<Value, bool> && !std::same_as<Value, char>;

class Message;

/// Whether a `Value` can be a value of a message: a text, a number or a message,
/// and not a `bool` or a character, which would show as a number.
template <typename Value>
inline constexpr bool kIsMessageValue = WholeNumber<Value> || std::floating_point<Value> ||
                                        std::convertible_to<const Value&, std::string_view> ||
                                        std::convertible_to<const Value&, const Message&>;

/// A text for the user: an English one, marked for translation, and the
/// values that go in its places. A value is a text of its own that is the
/// same in every language (a name, a number), or another message, which is
/// translated too.
class Message final {
public:
    /// What `english`, a marked text, is in another language.
    using Translate = std::function<std::string(const char* english)>;

    /// Nothing to say.
    Message() = default;

    /// `text` with `values` in its places, in order: each a text, a whole
    /// number, a real one (the shortest text that reads back as it), or a
    /// message.
    template <typename... Values>
        requires(kIsMessageValue<Values> && ...)
    explicit(sizeof...(Values) > 0)
        Message(TextFor<sizeof...(Values)> text, const Values&... values)
        : root_{.english = text.english(), .values = {}} {
        root_.values.reserve(sizeof...(Values));
        (add(values), ...);
    }

    /// `text` as it is, in every language: what another program or a library
    /// says, or the detail of a damaged file.
    [[nodiscard]] static Message verbatim(std::string_view text);

    /// The message in English.
    [[nodiscard]] std::string text() const;

    /// The message with each of its marked texts as `translate` gives it.
    /// The values go where the translation has their places, and a place with
    /// no value is left as it is written.
    [[nodiscard]] std::string text(const Translate& translate) const;

    /// Whether there is nothing to say.
    [[nodiscard]] bool empty() const noexcept { return std::string_view{root_.english}.empty(); }

    /// Whether two messages read the same in English.
    friend bool operator==(const Message& lhs, const Message& rhs) {
        return lhs.text() == rhs.text();
    }

private:
    /// A value: its text, or which of `nested_` it is.
    using Value = std::variant<std::string, std::size_t>;

    /// A marked text and its values.
    struct Part {
        const char* english = "";
        std::vector<Value> values;
    };

    void add(std::string_view value) { root_.values.emplace_back(std::string{value}); }
    template <std::floating_point Number>
    void add(Number value) {
        root_.values.emplace_back(std::format("{}", value));
    }
    void add(const Message& value);
    template <WholeNumber Number>
    void add(Number value) {
        root_.values.emplace_back(std::to_string(value));
    }

    [[nodiscard]] static std::string filled(const Part& part, const Translate& translate,
                                            const std::vector<std::string>& nested);

    Part root_;
    /// The messages that are values, at any depth, in one list rather than
    /// one in another, so that reading them takes no recursion. A message
    /// comes before its own values.
    std::vector<Part> nested_;
};

}  // namespace lilivy::core
