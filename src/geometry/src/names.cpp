// SPDX-License-Identifier: GPL-3.0-or-later
#include "names.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "lilivy/core/message.hpp"
#include "lilivy/geometry/native.hpp"

namespace lilivy::geometry::detail {

namespace {

constexpr std::uint32_t kFirstPrintable = 0x20;
constexpr std::uint32_t kDelete = 0x7F;
constexpr std::uint32_t kC1End = 0xA0;
constexpr std::uint32_t kBidiEmbeddingFirst = 0x202A;  // LRE, RLE, PDF, LRO, RLO.
constexpr std::uint32_t kBidiEmbeddingLast = 0x202E;
constexpr std::uint32_t kBidiIsolateFirst = 0x2066;  // LRI, RLI, FSI, PDI.
constexpr std::uint32_t kBidiIsolateLast = 0x2069;
constexpr std::uint32_t kSurrogateFirst = 0xD800;
constexpr std::uint32_t kSurrogateLast = 0xDFFF;
constexpr std::uint32_t kLastCodePoint = 0x10FFFF;

/// U+FFFD REPLACEMENT CHARACTER, in UTF-8.
constexpr std::string_view kReplacement = "\xEF\xBF\xBD";

/// A UTF-8 lead byte: the mask of its marker bits, the marker, the bits of
/// the code point it carries, the length of its sequence and the smallest
/// code point a sequence that long holds (a smaller one is an overlong
/// form, which RFC 3629 forbids).
struct Lead {
    std::uint32_t mask;
    std::uint32_t marker;
    std::uint32_t payload;
    std::size_t length;
    std::uint32_t minimum;
};
constexpr std::array<Lead, 4> kLeads{
    Lead{.mask = 0x80, .marker = 0x00, .payload = 0x7F, .length = 1, .minimum = 0},
    Lead{.mask = 0xE0, .marker = 0xC0, .payload = 0x1F, .length = 2, .minimum = 0x80},
    Lead{.mask = 0xF0, .marker = 0xE0, .payload = 0x0F, .length = 3, .minimum = 0x800},
    Lead{.mask = 0xF8, .marker = 0xF0, .payload = 0x07, .length = 4, .minimum = 0x10000}};
constexpr std::uint32_t kContinuationMask = 0xC0;
constexpr std::uint32_t kContinuationMarker = 0x80;
constexpr std::uint32_t kContinuationPayload = 0x3F;
constexpr unsigned kContinuationBits = 6;

/// Whether `code` is a control character a name may not hold: C0, DEL, C1,
/// or a bidirectional embedding, override or isolate, which can make a name
/// in a list read as another (#44).
constexpr bool is_control(std::uint32_t code) noexcept {
    return code < kFirstPrintable || (code >= kDelete && code < kC1End) ||
           (code >= kBidiEmbeddingFirst && code <= kBidiEmbeddingLast) ||
           (code >= kBidiIsolateFirst && code <= kBidiIsolateLast);
}

/// The lead `first` is, or null if it is no lead byte.
const Lead* lead_of(std::uint32_t first) noexcept {
    const auto index = static_cast<std::size_t>(std::ranges::distance(
        kLeads.begin(), std::ranges::find_if(kLeads, [first](const Lead& each) {
            return (first & each.mask) == each.marker;
        })));
    return index < kLeads.size() ? &kLeads.at(index) : nullptr;
}

/// What the bytes of a text at some place begin: a code point, or none
/// (`valid` false) where they are not valid UTF-8; and how many bytes that
/// takes, at least 1. An invalid sequence takes its lead and the
/// continuation bytes that follow it, up to the first that is none, or all
/// of its bytes when they are well formed but name no code point (an
/// overlong form, a surrogate, past U+10FFFF).
struct Decoded {
    std::uint32_t code;
    std::size_t length;
    bool valid;
};

Decoded decode(std::string_view text, std::size_t at) noexcept {
    const std::uint32_t first = static_cast<unsigned char>(text[at]);
    const Lead* const lead = lead_of(first);
    if (lead == nullptr) {
        return Decoded{.code = 0, .length = 1, .valid = false};
    }
    std::uint32_t code = first & lead->payload;
    std::size_t length = 1;
    while (length < lead->length) {
        if (at + length >= text.size()) {
            return Decoded{.code = 0, .length = length, .valid = false};
        }
        const std::uint32_t unit = static_cast<unsigned char>(text[at + length]);
        if ((unit & kContinuationMask) != kContinuationMarker) {
            return Decoded{.code = 0, .length = length, .valid = false};
        }
        code = (code << kContinuationBits) | (unit & kContinuationPayload);
        ++length;
    }
    const bool valid = code >= lead->minimum && code <= kLastCodePoint &&
                       (code < kSurrogateFirst || code > kSurrogateLast);
    return Decoded{.code = code, .length = length, .valid = valid};
}

}  // namespace

std::optional<core::Message> name_refusal(std::string_view text) {
    if (text.size() > kNativeNameCap) {
        return core::Message{core::marked("Message", "is longer than %1 bytes"), kNativeNameCap};
    }
    std::size_t at = 0;
    while (at < text.size()) {
        const Decoded next = decode(text, at);
        if (!next.valid) {
            return core::phrase("Message", "is not valid UTF-8");
        }
        if (is_control(next.code)) {
            return core::phrase("Message", "holds a control character");
        }
        at += next.length;
    }
    return std::nullopt;
}

std::string clean_name(std::string_view text) {
    std::string cleaned;
    cleaned.reserve(std::min(text.size(), kNativeNameCap));
    std::size_t at = 0;
    while (at < text.size()) {
        const Decoded next = decode(text, at);
        const std::string_view kept = next.valid ? text.substr(at, next.length) : kReplacement;
        at += next.length;
        if (next.valid && is_control(next.code)) {
            continue;
        }
        if (cleaned.size() + kept.size() > kNativeNameCap) {
            break;
        }
        cleaned += kept;
    }
    return cleaned;
}

}  // namespace lilivy::geometry::detail
