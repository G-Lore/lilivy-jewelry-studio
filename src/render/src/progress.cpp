// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/render/progress.hpp"

#include <algorithm>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <memory>
#include <optional>
#include <string_view>
#include <system_error>

namespace lilivy::render {

namespace {

/// `line` without the carriage return Windows leaves at its end.
std::string_view without_return(std::string_view line) noexcept {
    if (line.ends_with('\r')) {
        line.remove_suffix(1);
    }
    return line;
}

/// Takes `prefix` off the front of `text`; false, and nothing taken, if it
/// does not begin with it.
bool take(std::string_view& text, std::string_view prefix) noexcept {
    if (!text.starts_with(prefix)) {
        return false;
    }
    text.remove_prefix(prefix.size());
    return true;
}

/// Takes a whole number off the front of `text`: digits, with no sign.
template <std::unsigned_integral Number>
std::optional<Number> take_number(std::string_view& text) noexcept {
    Number value = 0;
    const char* const end = std::to_address(text.end());
    const auto [rest, error] = std::from_chars(std::to_address(text.begin()), end, value);
    if (error != std::errc{}) {
        return std::nullopt;
    }
    text = std::string_view(rest, end);
    return value;
}

constexpr bool in_a_name(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '.';
}

}  // namespace

std::optional<Progress> parse_progress(std::string_view line) noexcept {
    std::string_view rest = without_return(line);
    if (!take(rest, "lilivy ")) {
        return std::nullopt;
    }
    ProgressKind kind = ProgressKind::Samples;
    if (take(rest, "picture ")) {
        kind = ProgressKind::Picture;
    } else if (take(rest, "waiting ")) {
        kind = ProgressKind::Waiting;
    } else if (!take(rest, "progress ")) {
        return std::nullopt;
    }
    const auto shot = take_number<std::size_t>(rest);
    if (!shot || !take(rest, " ")) {
        return std::nullopt;
    }
    const auto done = take_number<std::size_t>(rest);
    if (!done || !take(rest, " ")) {
        return std::nullopt;
    }
    const auto samples = take_number<std::size_t>(rest);
    if (!samples || !rest.empty() || *samples == 0 || *done > *samples) {
        return std::nullopt;
    }
    return Progress{.kind = kind, .shot = *shot, .done = *done, .samples = *samples};
}

std::optional<ShotFailure> parse_shot_failure(std::string_view line) noexcept {
    std::string_view rest = without_return(line);
    if (!take(rest, "lilivy failed ")) {
        return std::nullopt;
    }
    const auto shot = take_number<std::size_t>(rest);
    if (!shot || !take(rest, " ") || rest.empty()) {
        return std::nullopt;
    }
    return ShotFailure{.shot = *shot, .reason = rest};
}

std::optional<BlenderVersion> parse_version(std::string_view line) noexcept {
    std::string_view rest = without_return(line);
    if (!take(rest, "Blender ")) {
        return std::nullopt;
    }
    const auto major = take_number<unsigned>(rest);
    if (!major || !take(rest, ".")) {
        return std::nullopt;
    }
    const auto minor = take_number<unsigned>(rest);
    if (!minor || !take(rest, ".")) {
        return std::nullopt;
    }
    const auto patch = take_number<unsigned>(rest);
    if (!patch || (!rest.empty() && !rest.starts_with(' '))) {
        return std::nullopt;
    }
    return BlenderVersion{.major = *major, .minor = *minor, .patch = *patch};
}

std::optional<std::string_view> parse_failure(std::string_view line) noexcept {
    constexpr std::string_view kMark = "Error: ";
    std::string_view rest = without_return(line);
    const std::size_t mark = rest.find(kMark);
    // At 0 it is Blender's own, which no name of an error stands before.
    if (mark == std::string_view::npos || mark == 0 ||
        !std::ranges::all_of(rest.substr(0, mark), in_a_name)) {
        return std::nullopt;
    }
    rest.remove_prefix(mark + kMark.size());
    if (rest.empty()) {
        return std::nullopt;
    }
    return rest;
}

}  // namespace lilivy::render
