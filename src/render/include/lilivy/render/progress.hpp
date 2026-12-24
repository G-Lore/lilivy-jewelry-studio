// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace lilivy::render {

// What is read of the lines a render prints: those of `render_scene.py`,
// whose top describes them, and the few of Blender's own that matter. A line
// comes without its end, or with a carriage return left of it.

/// What a line of the script's tells.
enum class ProgressKind : std::uint8_t {
    Samples,  ///< A batch of samples is done.
    Picture,  ///< The shot's file has been replaced by the picture so far.
    Waiting,  ///< The finished picture is whole in `finished<n>.png`, and waits for its place.
};

/// How far a shot has gone: `done` of `samples` samples a pixel, never more
/// than all of them, and never of none. The shot is finished when a
/// `Picture` has them all.
struct Progress {
    ProgressKind kind;
    std::size_t shot;  ///< Its place in the scene's shots, counted from 0.
    std::size_t done;
    std::size_t samples;

    friend constexpr bool operator==(const Progress& lhs, const Progress& rhs) noexcept = default;
};

/// The progress `line` tells; none if it is any other line.
[[nodiscard]] std::optional<Progress> parse_progress(std::string_view line) noexcept;

/// A shot that failed, and why, for a person to read. Those after it go on.
struct ShotFailure {
    std::size_t shot;         ///< Its place in the scene's shots, counted from 0.
    std::string_view reason;  ///< A part of the line, never empty.

    friend constexpr bool operator==(const ShotFailure& lhs,
                                     const ShotFailure& rhs) noexcept = default;
};

/// The failure of a shot `line` tells of; none if it is any other line.
[[nodiscard]] std::optional<ShotFailure> parse_shot_failure(std::string_view line) noexcept;

/// A version of Blender. Ordered: a later one is greater.
struct BlenderVersion {
    unsigned major;
    unsigned minor;
    unsigned patch;

    friend constexpr auto operator<=>(const BlenderVersion& lhs,
                                      const BlenderVersion& rhs) noexcept = default;
};

/// The oldest Blender that renders our scenes: the first whose Cycles has
/// dispersion (ADR028). `render_scene.py` refuses an older one too: change
/// both together.
inline constexpr BlenderVersion kMinimumBlender{.major = 5, .minor = 3, .patch = 0};

/// The version in the line Blender names itself on, `Blender 5.3.1`, with
/// anything after a space (`LTS`, a build's hash); none if it is any other
/// line.
[[nodiscard]] std::optional<BlenderVersion> parse_version(std::string_view line) noexcept;

/// What went wrong, from the line a Python error ends its report with
/// (`ValueError: the reason`): the reason, a part of `line`. None if it is
/// any other line, Blender's own `Error: script failed` among them, which
/// says nothing of why.
[[nodiscard]] std::optional<std::string_view> parse_failure(std::string_view line) noexcept;

}  // namespace lilivy::render
