// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/file_path.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace lilivy::geometry {

namespace {

constexpr std::u16string_view kExtended = u"\\\\?\\";

}  // namespace

std::u16string extended_length(std::u16string_view path) {
    constexpr std::u16string_view kDevice = u"\\\\.\\";
    constexpr std::u16string_view kNetwork = u"\\\\";
    if (path.starts_with(kExtended) || path.starts_with(kDevice)) {
        return std::u16string{path};
    }
    std::u16string extended{kExtended};
    if (path.starts_with(kNetwork)) {
        extended += u"UNC\\";
        path.remove_prefix(kNetwork.size());
    }
    extended += path;
    return extended;
}

std::filesystem::path any_length(const std::filesystem::path& path) {
#ifdef _WIN32
    // Windows takes a path of 259 characters at most; a job of `ui` writes its
    // file in a folder beside it, and `replace_file` under another name, which
    // come to 45 more.
    constexpr std::size_t kLongest = 200;
    // Nothing tidies a path in the extended form: made full, without `..`,
    // and with back slashes, before it.
    std::error_code error;
    const std::filesystem::path full = std::filesystem::absolute(path, error).lexically_normal();
    const std::u16string text = full.u16string();
    if (!error && (text.size() > kLongest || text.starts_with(kExtended))) {
        return std::filesystem::path{extended_length(text)};
    }
#endif
    return path;
}

}  // namespace lilivy::geometry
