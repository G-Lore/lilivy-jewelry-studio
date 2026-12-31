// SPDX-License-Identifier: GPL-3.0-or-later
#include "replace_file.hpp"

#include <gtest/gtest.h>

#include <array>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/file_path.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/native.hpp"
#include "lilivy/geometry/print.hpp"
#include "lilivy/geometry/rhino.hpp"
#include "lilivy/geometry/shape.hpp"
#include "unfinished.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using detail::replace_file;
using detail::through_stream;

using Written = std::expected<void, GeometryError>;

constexpr std::string_view kOld = "the old file";
constexpr std::string_view kNew = "the new file";

std::string text_of(const std::filesystem::path& path) {
    std::ifstream file{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

void write_text(const std::filesystem::path& path, std::string_view text) {
    std::ofstream file{path, std::ios::binary};
    file << text;
}

detail::WriteFile writes(std::string_view text) {
    return through_stream([text](std::ofstream& out) { return static_cast<bool>(out << text); });
}

/// That `written` was refused with a message that names `path` and holds
/// `why`.
void expect_refused(const Written& written, const std::filesystem::path& path,
                    std::string_view why) {
    ASSERT_FALSE(written.has_value());
    EXPECT_EQ(written.error().kind, GeometryErrorKind::InvalidArgument);
    EXPECT_EQ(written.error().message.text(), std::format("{}: {}", path.filename().string(), why));
}

/// A writer of the geometry layer, given a cube to write, and the extension
/// its files have.
struct Writer {
    std::string_view extension;
    Written (*write)(const std::filesystem::path& path, const Shape& shape);
};

std::array<ExportObject, 1> labelled(const Shape& shape) {
    return {ExportObject{.name = "Cube",
                         .layer = "Metal",
                         .colour = core::Rgb{.red = 212, .green = 175, .blue = 55},
                         .shape = shape}};
}

constexpr std::array kWriters{
    Writer{.extension = "lilivy",
           .write = [](const std::filesystem::path& path,
                       const Shape& /*shape*/) { return save_document(path, Document{}); }},
    Writer{.extension = "print.stl",
           .write = [](const std::filesystem::path& path, const Shape& shape) -> Written {
               return export_print_stl(path, std::array{shape}, PrintOptions{})
                   .transform([](const PrintReport& /*report*/) {});
           }},
    Writer{.extension = "3dm",
           .write =
               [](const std::filesystem::path& path, const Shape& shape) {
                   return export_3dm(path, labelled(shape), RhinoExportOptions{},
                                     Interrupt::never())
                       .transform([](const RhinoExportReport& /*report*/) {});
               }},
    Writer{.extension = "step",
           .write = [](const std::filesystem::path& path,
                       const Shape& shape) { return export_step(path, labelled(shape)); }},
    Writer{.extension = "stl", .write = [](const std::filesystem::path& path, const Shape& shape) {
               return export_stl(path, std::array{shape}, Millimetres{0.05}, true);
           }}};

Shape cube() { return make_box(Millimetres{10.0}, Millimetres{10.0}, Millimetres{10.0}).value(); }

/// Each test's own directory, removed after it.
class ReplaceFile : public ::testing::Test {
protected:
    void SetUp() override {
        const auto* const test = ::testing::UnitTest::GetInstance()->current_test_info();
        std::random_device random;
        directory_ = std::filesystem::temp_directory_path() /
                     std::format("lilivy-replace-{}-{}", test->name(), random());
        std::filesystem::create_directories(directory_);
    }

    void TearDown() override {
        std::error_code ignored;
        std::filesystem::remove_all(directory_, ignored);
    }

    [[nodiscard]] std::filesystem::path file(std::string_view name) const {
        return directory_ / name;
    }

    [[nodiscard]] std::size_t unfinished() const { return unfinished_in(directory_); }

private:
    std::filesystem::path directory_;
};

TEST_F(ReplaceFile, WritesAFileOrPutsItInPlaceOfTheOneThere) {
    const auto path = file("ring");
    ASSERT_TRUE(replace_file(path, writes(kOld)).has_value());
    EXPECT_EQ(text_of(path), kOld);
    ASSERT_TRUE(replace_file(path, writes(kNew)).has_value());
    EXPECT_EQ(text_of(path), kNew);
    EXPECT_EQ(unfinished(), 0U);
}

TEST_F(ReplaceFile, AWriteThatFailsLeavesTheOldFile) {
    const auto path = file("ring");
    write_text(path, kOld);
    const auto written = replace_file(path, through_stream([](std::ofstream& out) {
                                          out << kNew;
                                          return false;
                                      }));
    expect_refused(written, path, "the file cannot be written");
    EXPECT_EQ(text_of(path), kOld);
    EXPECT_EQ(unfinished(), 0U);
}

// The kernel's writers throw: `guarded`, around each writer, catches it.
TEST_F(ReplaceFile, AWriteThatThrowsLeavesTheOldFileAndNothingBesideIt) {
    const auto path = file("ring");
    write_text(path, kOld);
    const detail::WriteFile throws = [](const std::filesystem::path& name) -> bool {
        write_text(name, kNew);
        throw std::runtime_error{"no more"};
    };
    EXPECT_THROW(static_cast<void>(replace_file(path, throws)), std::runtime_error);
    EXPECT_EQ(text_of(path), kOld);
    EXPECT_EQ(unfinished(), 0U);
}

// The last step of an export that a job of `ui` writes in a folder of its own.
TEST_F(ReplaceFile, AMoveKeepsTheLinkAndWhoMayReadTheFile) {
    using std::filesystem::perms;
    const auto path = file("ring");
    const auto link = file("link");
    const auto staged = file("staged");
    write_text(path, kOld);
    std::filesystem::permissions(path, perms::owner_read | perms::owner_write);
    const perms before = std::filesystem::status(path).permissions();
    write_text(staged, kNew);
    std::error_code error;
    std::filesystem::create_symlink(path, link, error);
    if (error) {
        GTEST_SKIP() << "no symbolic link can be made here: " << error.message();
    }
    ASSERT_TRUE(move_over(staged, link).has_value());
    EXPECT_TRUE(std::filesystem::is_symlink(link));
    EXPECT_EQ(text_of(path), kNew);
    EXPECT_EQ(std::filesystem::status(path).permissions(), before);
    EXPECT_FALSE(std::filesystem::exists(staged));
}

TEST_F(ReplaceFile, AMoveThatCannotBeMadeLeavesBothFiles) {
    const auto path = file("ring");
    const auto staged = file("staged");
    std::filesystem::create_directories(path / "within");
    write_text(staged, kNew);
    expect_refused(move_over(staged, path), path, "the file cannot be replaced");
    EXPECT_TRUE(std::filesystem::exists(path / "within"));
    EXPECT_EQ(text_of(staged), kNew);
}

// Another file system, where there is one to try: the file is copied there.
TEST_F(ReplaceFile, AMoveFollowsALinkToAnotherDisk) {
    const std::filesystem::path other{"/dev/shm"};
    std::error_code error;
    if (!std::filesystem::is_directory(other, error)) {
        GTEST_SKIP() << "no other file system here";
    }
    std::random_device random;
    const auto path = other / std::format("lilivy-replace-{}", random());
    const auto staged = file("staged");
    write_text(path, kOld);
    write_text(staged, kNew);
    std::filesystem::create_symlink(path, file("link"));
    const Written moved = move_over(staged, file("link"));
    EXPECT_TRUE(moved.has_value());
    EXPECT_EQ(text_of(path), kNew);
    EXPECT_FALSE(std::filesystem::exists(staged));
    std::filesystem::remove(path);
}

// What a loss of power would find: the new file is asked to the disk once it
// is whole, and while the old one still has its name.
TEST_F(ReplaceFile, FlushesTheNewFileBeforeItTakesTheOldOnesPlace) {
    const auto path = file("ring");
    write_text(path, kOld);
    std::string flushed;
    std::string there;
    const auto written = replace_file(path, writes(kNew), [&](const std::filesystem::path& name) {
        flushed = text_of(name);
        there = text_of(path);
        return true;
    });
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(flushed, kNew);
    EXPECT_EQ(there, kOld);
    EXPECT_EQ(text_of(path), kNew);
}

TEST_F(ReplaceFile, AFlushThatFailsLeavesTheOldFile) {
    const auto path = file("ring");
    write_text(path, kOld);
    const auto written = replace_file(path, writes(kNew),
                                      [](const std::filesystem::path& /*name*/) { return false; });
    expect_refused(written, path, "the file cannot be written");
    EXPECT_EQ(text_of(path), kOld);
    EXPECT_EQ(unfinished(), 0U);
}

TEST_F(ReplaceFile, FlushesOnlyAFileThatIsThere) {
    write_text(file("ring"), kNew);
    EXPECT_TRUE(detail::flush_to_disk(file("ring")));
    EXPECT_FALSE(detail::flush_to_disk(file("none")));
}

TEST_F(ReplaceFile, RefusesAFolderThatIsNotThere) {
    const auto path = file("none") / "ring";
    expect_refused(replace_file(path, writes(kNew)), path, "the file cannot be written");
}

TEST_F(ReplaceFile, RefusesAFoldersNameAndLeavesNothingBesideIt) {
    const auto path = file("ring");
    std::filesystem::create_directories(path / "within");
    expect_refused(replace_file(path, writes(kNew)), path, "the file cannot be replaced");
    EXPECT_TRUE(std::filesystem::exists(path / "within"));
    EXPECT_EQ(unfinished(), 0U);
}

TEST_F(ReplaceFile, KeepsWhoMayReadTheFile) {
    using std::filesystem::perms;
    const auto path = file("ring");
    write_text(path, kOld);
    std::filesystem::permissions(path, perms::owner_read | perms::owner_write);
    const perms before = std::filesystem::status(path).permissions();
    ASSERT_TRUE(replace_file(path, writes(kNew)).has_value());
    EXPECT_EQ(text_of(path), kNew);
    EXPECT_EQ(std::filesystem::status(path).permissions(), before);
}

TEST_F(ReplaceFile, RefusesAFileThatIsReadOnly) {
    using std::filesystem::perms;
    const auto path = file("ring");
    write_text(path, kOld);
    std::filesystem::permissions(path, perms::owner_read | perms::group_read | perms::others_read);
    if (std::ofstream{path, std::ios::binary | std::ios::app}.is_open()) {
        GTEST_SKIP() << "whoever runs this may write to any file";
    }
    expect_refused(replace_file(path, writes(kNew)), path, "the file cannot be replaced");
    EXPECT_EQ(text_of(path), kOld);
    EXPECT_EQ(unfinished(), 0U);
    std::filesystem::permissions(path, perms::owner_all);  // So that Windows can remove it.
}

// A link to a link, each in a folder of its own and relative to it, and one
// to a file that is not there yet.
TEST_F(ReplaceFile, WritesWhereASymbolicLinkLeads) {
    std::filesystem::create_directory(file("designs"));
    const auto design = file("designs") / "ring";
    write_text(design, kOld);
    std::error_code error;
    std::filesystem::create_symlink("ring", file("designs") / "latest", error);
    if (error) {
        GTEST_SKIP() << "no symbolic link can be made here: " << error.message();
    }
    std::filesystem::create_symlink(std::filesystem::path{"designs"} / "latest", file("link"));
    std::filesystem::create_symlink(file("designs") / "new", file("to-new"));

    ASSERT_TRUE(replace_file(file("link"), writes(kNew)).has_value());
    ASSERT_TRUE(replace_file(file("to-new"), writes(kNew)).has_value());
    EXPECT_TRUE(std::filesystem::is_symlink(file("link")));
    EXPECT_TRUE(std::filesystem::is_symlink(file("designs") / "latest"));
    EXPECT_FALSE(std::filesystem::is_symlink(design));
    EXPECT_EQ(text_of(design), kNew);
    EXPECT_TRUE(std::filesystem::is_symlink(file("to-new")));
    EXPECT_EQ(text_of(file("designs") / "new"), kNew);
    EXPECT_EQ(unfinished(), 0U);
}

TEST(FilePath, TakesTheFormWindowsTakesAtAnyLength) {
    EXPECT_EQ(extended_length(uR"(C:\rings\a b.lilivy)"), uR"(\\?\C:\rings\a b.lilivy)");
    EXPECT_EQ(extended_length(uR"(\\shop\rings\a.lilivy)"), uR"(\\?\UNC\shop\rings\a.lilivy)");
    EXPECT_EQ(extended_length(uR"(\\?\C:\a.lilivy)"), uR"(\\?\C:\a.lilivy)");
    EXPECT_EQ(extended_length(uR"(\\.\NUL)"), uR"(\\.\NUL)");
    const std::filesystem::path named{u"rings/\u00F1and\u00FA.lilivy"};
    EXPECT_EQ(any_length(named), named);
}

// On Windows a link says where it leads in the plain form, which such a
// length does not take: one deep in folders, up and down again, and one to a
// file as deep.
TEST_F(ReplaceFile, WritesWhereALinkLeadsDeepInFolders) {
    constexpr std::size_t kDeep = 245;
    std::filesystem::path folder = file("designs");
    while (folder.native().size() < kDeep) {
        folder /= "dddddddddddddddddddd";
    }
    std::filesystem::create_directories(any_length(folder));
    const auto design = any_length(folder / "ring");
    write_text(design, kOld);
    const auto up = std::filesystem::path{".."} / folder.filename() / "ring";
    std::error_code error;
    std::filesystem::create_symlink(up, any_length(folder / "link"), error);
    if (error) {
        GTEST_SKIP() << "no symbolic link can be made here: " << error.message();
    }
    // A link to that link, and one from outside.
    std::filesystem::create_symlink(std::filesystem::path{".."} / folder.filename() / "link",
                                    any_length(folder / "again"));
    std::filesystem::create_symlink(any_length(folder / "ring"), file("to-deep"));

    ASSERT_TRUE(replace_file(any_length(folder / "again"), writes(kNew)).has_value());
    EXPECT_EQ(text_of(design), kNew);
    EXPECT_TRUE(std::filesystem::is_symlink(any_length(folder / "again")));
    ASSERT_TRUE(replace_file(file("to-deep"), writes(kOld)).has_value());
    EXPECT_EQ(text_of(design), kOld);
    EXPECT_TRUE(std::filesystem::is_symlink(any_length(folder / "link")));
    EXPECT_TRUE(std::filesystem::is_symlink(file("to-deep")));
    // From the deepest up: `TearDown` cannot reach them on Windows.
    for (; folder != file("designs"); folder = folder.parent_path()) {
        std::filesystem::remove_all(any_length(folder));
    }
}

// Links that go round lead nowhere: the save neither hangs nor fails.
TEST_F(ReplaceFile, EndsWhenLinksGoRound) {
    std::error_code error;
    std::filesystem::create_symlink("two", file("one"), error);
    if (error) {
        GTEST_SKIP() << "no symbolic link can be made here: " << error.message();
    }
    std::filesystem::create_symlink("one", file("two"));
    ASSERT_TRUE(replace_file(file("one"), writes(kNew)).has_value());
    EXPECT_EQ(text_of(file("one")), kNew);
}

// A user's own file named as the target with `.tmp` after it was once
// written over, then renamed away.
TEST_F(ReplaceFile, EveryWriterKeepsTheFilesBesideItsOwn) {
    const Shape shape = cube();
    for (const Writer& writer : kWriters) {
        SCOPED_TRACE(writer.extension);
        const auto path = file(std::format("ring.{}", writer.extension));
        auto beside = path;
        beside += ".tmp";
        write_text(path, kOld);
        write_text(beside, "the user's own");
        const Written written = writer.write(path, shape);
        ASSERT_TRUE(written.has_value()) << written.error().message.text();
        EXPECT_NE(text_of(path), kOld);
        EXPECT_FALSE(text_of(path).empty());
        EXPECT_EQ(text_of(beside), "the user's own");
        EXPECT_EQ(unfinished(), 0U);
        // The name it was written under is nowhere in it.
        EXPECT_EQ(text_of(path).find(".lilivy-"), std::string::npos);
    }
}

TEST_F(ReplaceFile, EveryWriterKeepsALink) {
    const Shape shape = cube();
    for (const Writer& writer : kWriters) {
        SCOPED_TRACE(writer.extension);
        const auto path = file(std::format("ring.{}", writer.extension));
        const auto link = file(std::format("link.{}", writer.extension));
        write_text(path, kOld);
        std::error_code error;
        std::filesystem::create_symlink(path, link, error);
        if (error) {
            GTEST_SKIP() << "no symbolic link can be made here: " << error.message();
        }
        ASSERT_TRUE(writer.write(link, shape).has_value());
        EXPECT_TRUE(std::filesystem::is_symlink(link));
        EXPECT_NE(text_of(path), kOld);
    }
}

TEST_F(ReplaceFile, EveryWriterRefusesAFolderThatIsNotThere) {
    const Shape shape = cube();
    for (const Writer& writer : kWriters) {
        SCOPED_TRACE(writer.extension);
        const auto path = file("none") / std::format("ring.{}", writer.extension);
        expect_refused(writer.write(path, shape), path, "the file cannot be written");
    }
}

}  // namespace
}  // namespace lilivy::geometry
