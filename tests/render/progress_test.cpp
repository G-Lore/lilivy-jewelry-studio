// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/render/progress.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <string_view>

namespace lilivy::render {
namespace {

TEST(ParseProgress, ReadsTheLinesOfTheScript) {
    EXPECT_EQ(parse_progress("lilivy progress 0 32 256"),
              (Progress{.kind = ProgressKind::Samples, .shot = 0, .done = 32, .samples = 256}));
    EXPECT_EQ(parse_progress("lilivy picture 12 1024 1024"),
              (Progress{.kind = ProgressKind::Picture, .shot = 12, .done = 1024, .samples = 1024}));
    EXPECT_EQ(parse_progress("lilivy waiting 3 256 256"),
              (Progress{.kind = ProgressKind::Waiting, .shot = 3, .done = 256, .samples = 256}));
}

TEST(ParseProgress, TakesTheCarriageReturnWindowsLeaves) {
    EXPECT_EQ(parse_progress("lilivy progress 1 64 256\r"),
              (Progress{.kind = ProgressKind::Samples, .shot = 1, .done = 64, .samples = 256}));
}

TEST(ParseProgress, LeavesEveryOtherLineAlone) {
    for (const std::string_view line :
         {"", "\r", "lilivy", "lilivy ", "lilivy progress", "lilivy progress 0 32",
          "lilivy progress 0 32 ", "lilivy progress 0 32 256 9", "lilivy progress 0 32 256 ",
          "lilivy progress 0  32 256", "lilivy progress -1 32 256", "lilivy progress +1 32 256",
          "lilivy progress 0 32.5 256", "lilivy progress a b c", "lilivy resting 0 32 256",
          " lilivy progress 0 32 256", "Lilivy progress 0 32 256",
          "00:10.342  render           | Saved: '/tmp/lilivy progress 0 32 256'",
          "Blender 5.3.1"}) {
        EXPECT_FALSE(parse_progress(line).has_value()) << '"' << line << '"';
    }
}

// The run divides by the samples and shows the share done.
TEST(ParseProgress, RefusesNumbersThatAreNoShare) {
    EXPECT_FALSE(parse_progress("lilivy progress 0 0 0").has_value());
    EXPECT_FALSE(parse_progress("lilivy progress 0 257 256").has_value());
    EXPECT_FALSE(parse_progress("lilivy progress 0 1 99999999999999999999999").has_value());
    EXPECT_TRUE(parse_progress("lilivy progress 0 0 256").has_value());
}

TEST(ParseShotFailure, ReadsTheShotAndTheReason) {
    EXPECT_EQ(parse_shot_failure("lilivy failed 4 Error: no space left"),
              (ShotFailure{.shot = 4, .reason = "Error: no space left"}));
    EXPECT_EQ(parse_shot_failure("lilivy failed 0 MemoryError\r"),
              (ShotFailure{.shot = 0, .reason = "MemoryError"}));
}

TEST(ParseShotFailure, LeavesEveryOtherLineAlone) {
    for (const std::string_view line :
         {"", "lilivy failed", "lilivy failed 4", "lilivy failed 4 ", "lilivy failed 4 \r",
          "lilivy failed four reasons", "lilivy failed -1 reason", " lilivy failed 4 reason",
          "lilivy picture 0 32 256", "RuntimeError: lilivy failed 4 reason"}) {
        EXPECT_FALSE(parse_shot_failure(line).has_value()) << '"' << line << '"';
    }
}

TEST(ParseVersion, ReadsTheLineBlenderNamesItselfOn) {
    const BlenderVersion version{.major = 5, .minor = 3, .patch = 1};
    EXPECT_EQ(parse_version("Blender 5.3.1"), version);
    EXPECT_EQ(parse_version("Blender 5.3.1\r"), version);
    EXPECT_EQ(parse_version("Blender 5.3.1 LTS"), version);
    EXPECT_EQ(parse_version("Blender 5.3.1 (hash 6dba84d904e6 built 2026-12-08 01:31:17)"),
              version);
    EXPECT_EQ(parse_version("Blender 10.0.12"),
              (BlenderVersion{.major = 10, .minor = 0, .patch = 12}));
}

TEST(ParseVersion, LeavesEveryOtherLineAlone) {
    for (const std::string_view line :
         {"", "Blender", "Blender ", "Blender 5", "Blender 5.3", "Blender 5.3.", "Blender 5.3.x",
          "Blender 5.3.1.2", "Blender 5.3.1b", "Blender v5.3.1", "Blender quit", "blender 5.3.1",
          "GNU bash, version 5.2.21(1)-release", "\tbuild date: 2026-12-08"}) {
        EXPECT_FALSE(parse_version(line).has_value()) << '"' << line << '"';
    }
}

TEST(BlenderVersion, IsOrderedByItsPartsAsNumbers) {
    EXPECT_LT((BlenderVersion{.major = 5, .minor = 2, .patch = 9}), kMinimumBlender);
    EXPECT_LT((BlenderVersion{.major = 4, .minor = 12, .patch = 0}), kMinimumBlender);
    EXPECT_GE((BlenderVersion{.major = 5, .minor = 3, .patch = 0}), kMinimumBlender);
    EXPECT_GT((BlenderVersion{.major = 5, .minor = 10, .patch = 0}),
              (BlenderVersion{.major = 5, .minor = 9, .patch = 4}));
}

TEST(ParseFailure, GivesTheReasonOfAPythonError) {
    EXPECT_EQ(parse_failure("ValueError: scene.json has format 2, not 1"),
              "scene.json has format 2, not 1");
    EXPECT_EQ(parse_failure("json.decoder.JSONDecodeError: Expecting value: line 1\r"),
              "Expecting value: line 1");
    EXPECT_EQ(parse_failure("RuntimeError: Error: Cannot open file"), "Error: Cannot open file");
}

TEST(ParseFailure, LeavesEveryOtherLineAlone) {
    for (const std::string_view line :
         {"", "MemoryError", "ValueError: ", "Error: script failed, file: 'x', exiting.",
          "    raise ValueError(f\"Error: {x}\")", "The Error: not one",
          "00:00.013  color_management | ERROR OpenColorIO Error: Error: Loading",
          "lilivy progress 0 32 256"}) {
        EXPECT_FALSE(parse_failure(line).has_value()) << '"' << line << '"';
    }
}

}  // namespace
}  // namespace lilivy::render
