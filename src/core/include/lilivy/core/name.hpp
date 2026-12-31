// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The rules a name of an object or a layer keeps, wherever it comes from: a
// person who types it, or a file (#44).

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "lilivy/core/message.hpp"

namespace lilivy::core {

/// The longest name, of a layer or an object, in bytes of UTF-8.
inline constexpr std::size_t kNameCap = 1'024;

/// Why `text` cannot be a name, completing a sentence whose subject is the
/// name; nothing if it can be one. A name is valid UTF-8, at most `kNameCap`
/// bytes long, and holds no control character: C0, DEL, C1, or a
/// bidirectional embedding, override or isolate, which can make a name in a
/// list read as another.
[[nodiscard]] std::optional<Message> name_refusal(std::string_view text);

/// `text`, a name read from a file, made one `name_refusal` takes: each
/// sequence of bytes that is not valid UTF-8 becomes U+FFFD, every control
/// character is dropped, and the name ends before the first character that
/// would make it longer than `kNameCap` bytes, so that no character is cut.
/// A name of nothing but control characters comes out empty.
[[nodiscard]] std::string clean_name(std::string_view text);

}  // namespace lilivy::core
