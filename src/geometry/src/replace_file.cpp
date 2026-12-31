// SPDX-License-Identifier: GPL-3.0-or-later
#include "replace_file.hpp"

#include <fcntl.h>

#include <cerrno>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <ios>
#include <random>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <io.h>
#include <share.h>
#else
#include <unistd.h>
#endif

#include "file_errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/file_path.hpp"

namespace lilivy::geometry::detail {

namespace {

/// How many symbolic links are followed one after another: as many as Linux
/// follows before it takes them for a loop.
constexpr int kLinkCap = 40;

/// The file `path` leads to: itself, or what the symbolic links from it end
/// at, whether or not there is a file there. Of links that go round, one of
/// them. A link names its file in its own form, so what each leads to is put
/// in the one a path of any length needs, and the next can be read.
std::filesystem::path followed(const std::filesystem::path& path) {
    std::filesystem::path target = path;
    std::error_code error;
    for (int links = 0; links < kLinkCap && std::filesystem::is_symlink(target, error); ++links) {
        const std::filesystem::path next = std::filesystem::read_symlink(target, error);
        if (error) {
            break;
        }
        // `next` itself, if absolute.
        target = any_length(target.parent_path() / next);
    }
    return target;
}

/// Whether the file at `path` may be written to; it is not changed.
bool writable(const std::filesystem::path& path) {
    return std::fstream{path, std::ios::binary | std::ios::in | std::ios::out}.is_open();
}

/// A name beside `target` that no file is likely to have.
std::filesystem::path name_beside(const std::filesystem::path& target) {
    std::random_device random;
    std::uniform_int_distribution<std::uint64_t> any;
    return target.parent_path() / std::format(".lilivy-{:016x}.tmp", any(random));
}

#ifndef _WIN32

/// Flushes what is open for reading at `path`: a file, or a folder, whose
/// names then are on the disk.
bool flushed(const std::filesystem::path& path) noexcept {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,hicpp-vararg): POSIX declares it so.
    const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) {
        return false;
    }
    // EINVAL and ENOTSUP: the file system has no such thing to do.
    const bool done = ::fsync(file) == 0 || errno == EINVAL || errno == ENOTSUP;
    ::close(file);
    return done;
}

#endif

/// Puts the file at `from` in the place of `target`, in one step and with the
/// permissions of the one there; why not, `target` as it was, if it cannot. A
/// rename asks leave of the folder alone, so a file its owner has made
/// read-only is asked first.
std::error_code put_over(const std::filesystem::path& from, const std::filesystem::path& target) {
    std::error_code error;
    const std::filesystem::file_status there = std::filesystem::status(target, error);
    if (std::filesystem::is_regular_file(there)) {
        if (!writable(target)) {
            return std::make_error_code(std::errc::permission_denied);
        }
        std::filesystem::permissions(from, there.permissions(), error);
    }
    std::filesystem::rename(from, target, error);
    if (error) {
        return error;
    }
#ifndef _WIN32
    // The rename is on the disk only once the folder is. The new file is in
    // place whatever this says, so a failure is no refusal.
    const std::filesystem::path folder = target.parent_path();
    static_cast<void>(flushed(folder.empty() ? std::filesystem::path{"."} : folder));
#endif
    return {};
}

/// An empty file made at a name of its own, and removed with this unless it
/// was moved from there: so nothing is left of it if what writes it throws.
class Temporary {
public:
    explicit Temporary(std::filesystem::path name) : name_{std::move(name)} {
        // Refused where a file is there already, which is then not ours.
        const std::ofstream file{name_, std::ios::binary | std::ios::noreplace};
        made_ = file.is_open();
    }
    ~Temporary() {
        if (made_) {
            std::error_code ignored;
            std::filesystem::remove(name_, ignored);
        }
    }
    Temporary(const Temporary&) = delete;
    Temporary& operator=(const Temporary&) = delete;
    Temporary(Temporary&&) = delete;
    Temporary& operator=(Temporary&&) = delete;

    [[nodiscard]] bool made() const noexcept { return made_; }
    [[nodiscard]] const std::filesystem::path& name() const noexcept { return name_; }

    /// Puts the file in the place of `target` (`put_over`); false, `target` as
    /// it was, if it cannot be.
    [[nodiscard]] bool move_over(const std::filesystem::path& target) {
        const std::error_code error = put_over(name_, target);
        made_ = static_cast<bool>(error);
        return !error;
    }

private:
    std::filesystem::path name_;
    bool made_ = false;
};

}  // namespace

#ifdef _WIN32

bool flush_to_disk(const std::filesystem::path& path) noexcept {
    int file = -1;
    if (::_wsopen_s(&file, path.c_str(), _O_RDWR | _O_BINARY, _SH_DENYNO, 0) != 0) {
        return false;
    }
    bool done = ::_commit(file) == 0;
    if (!done) {
        // What `FlushFileBuffers` says of a file system, a network share's
        // for one, that has no such thing to do.
        constexpr unsigned long kInvalidFunction = 1;
        constexpr unsigned long kNotSupported = 50;
        unsigned long why = 0;
        done = ::_get_doserrno(&why) == 0 && (why == kInvalidFunction || why == kNotSupported);
    }
    ::_close(file);
    return done;
}

#else

bool flush_to_disk(const std::filesystem::path& path) noexcept { return flushed(path); }

#endif

std::expected<void, GeometryError> replace_file(
    const std::filesystem::path& path, const WriteFile& write,
    const std::function<bool(const std::filesystem::path&)>& flush) {
    const std::filesystem::path target = followed(path);
    Temporary written{name_beside(target)};
    if (!written.made() || !write(written.name()) || !flush(written.name())) {
        return file_error(path, GeometryErrorKind::InvalidArgument,
                          core::marked("Message", "the file cannot be written"));
    }
    if (!written.move_over(target)) {
        return file_error(path, GeometryErrorKind::InvalidArgument,
                          core::marked("Message", "the file cannot be replaced"));
    }
    return {};
}

}  // namespace lilivy::geometry::detail

namespace lilivy::geometry {

std::expected<void, GeometryError> move_over(const std::filesystem::path& from,
                                             const std::filesystem::path& path) noexcept {
    return detail::guarded([&]() -> std::expected<void, GeometryError> {
        const std::error_code error = detail::put_over(from, detail::followed(path));
        if (error == std::errc::cross_device_link) {
            // A link can lead to another disk, where no rename reaches.
            auto copied = detail::replace_file(path, [&from](const std::filesystem::path& name) {
                std::error_code failed;
                return std::filesystem::copy_file(
                    from, name, std::filesystem::copy_options::overwrite_existing, failed);
            });
            if (copied) {
                std::error_code ignored;
                std::filesystem::remove(from, ignored);
            }
            return copied;
        }
        if (error) {
            return detail::file_error(path, GeometryErrorKind::InvalidArgument,
                                      core::marked("Message", "the file cannot be replaced"));
        }
        return {};
    });
}

}  // namespace lilivy::geometry
