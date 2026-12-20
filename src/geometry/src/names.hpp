// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the rules a name of an object or a layer
// keeps, which every file it comes from or goes to shares (#44).

#include <optional>
#include <string>
#include <string_view>

namespace lilivy::geometry::detail {

/// Why `text` cannot be a name in a document file, completing a sentence
/// whose subject is the name; nothing if it can be one. A name is valid
/// UTF-8, at most `kNativeNameCap` bytes long, and holds no control
/// character: C0, DEL, C1, or a bidirectional embedding, override or
/// isolate, which can make a name in a list read as another.
[[nodiscard]] std::optional<std::string> name_refusal(std::string_view text);

}  // namespace lilivy::geometry::detail
