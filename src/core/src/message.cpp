// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/core/message.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace lilivy::core {
namespace {

/// The text of a message that is not translated: its one value.
constexpr const char* kVerbatim = "%1";

}  // namespace

Message Message::verbatim(std::string_view text) {
    Message message;
    message.root_.english = kVerbatim;
    message.add(text);
    return message;
}

std::string Message::text() const {
    return text([](const char* english) { return std::string{english}; });
}

std::string Message::text(const Translate& translate) const {
    // From the last: a message comes before its values.
    std::vector<std::string> texts(nested_.size());
    for (std::size_t index = nested_.size(); index > 0; --index) {
        texts.at(index - 1) = filled(nested_.at(index - 1), translate, texts);
    }
    return filled(root_, translate, texts);
}

void Message::add(const Message& value) {
    // `value` goes at `first`, and what is nested in it right after.
    const std::size_t first = nested_.size();
    const auto moved = [first](Part part) {
        for (Value& each : part.values) {
            if (auto* const index = std::get_if<std::size_t>(&each)) {
                *index += first + 1;
            }
        }
        return part;
    };
    root_.values.emplace_back(first);
    nested_.reserve(first + 1 + value.nested_.size());
    nested_.push_back(moved(value.root_));
    std::ranges::transform(value.nested_, std::back_inserter(nested_), moved);
}

std::string Message::filled(const Part& part, const Translate& translate,
                            const std::vector<std::string>& nested) {
    const std::string_view english{part.english};
    if (english.empty()) {
        return {};
    }
    const std::string shown = english == kVerbatim ? std::string{english} : translate(part.english);
    // In one pass, so that a value that has a "%1" of its own keeps it.
    std::string result;
    std::size_t at = 0;
    while (at < shown.size()) {
        const std::size_t place = detail::place_at(shown, at);
        if (place >= part.values.size()) {
            result += shown.at(at);
            ++at;
            continue;
        }
        const Value& value = part.values.at(place);
        const auto* const index = std::get_if<std::size_t>(&value);
        result += index != nullptr ? nested.at(*index) : std::get<std::string>(value);
        at += 2;
    }
    return result;
}

}  // namespace lilivy::core
