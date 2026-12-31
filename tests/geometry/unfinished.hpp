// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <string_view>

namespace lilivy::geometry {

/// How many files that a writer of the geometry layer had not finished are
/// left in `folder` (`detail::replace_file`).
[[nodiscard]] inline std::size_t unfinished_in(const std::filesystem::path& folder) {
    return static_cast<std::size_t>(
        std::ranges::count_if(std::filesystem::directory_iterator{folder}, [](const auto& entry) {
            return entry.path().filename().string().starts_with(".lilivy-");
        }));
}

}  // namespace lilivy::geometry
