// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the ui layer: what the command panel's sources share.
// `command_panel.cpp` holds the commands, `command_rings.cpp` the ring
// commands, `command_pave.cpp` the pavé, `command_render.cpp` the render,
// and `command_prompts.cpp` the waits (for arguments, for edges, for points
// on surfaces) that answer them.

#include <QString>
#include <QStringView>
#include <QtLogging>

#include <cstddef>
#include <expected>
#include <span>
#include <utility>
#include <variant>

#include "lilivy/core/command_line.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/cutter.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/command_panel.hpp"

namespace lilivy::ui::detail {

/// What an echoed line starts with; a caret is indented past it.
inline constexpr QStringView kPrompt = u"> ";

/// What the input line shows when nothing is typed and no command waits.
inline QString command_placeholder() {
    return CommandPanel::tr("Type a command; Tab completes it");
}

/// What `argument` is called when it is asked for, translated, in lower
/// case: "radius", or "centre point" for the point named `centre`. Empty for
/// one that has no title, which no required argument may be. The names in
/// the specs stay in English, as what is typed does.
[[nodiscard]] QString argument_title(const core::ArgumentSpec& argument);

using Made = std::expected<geometry::Shape, geometry::GeometryError>;

/// How near neighbouring girdles of stones set by a command may come under
/// the gap asked for and still keep it: what a retry would gain is lost in
/// the kernel's tolerance. The gap measured is the solids' own, between
/// their girdle polygons, whose corners stand 0.12 % of the radius beyond
/// the round's circle: two straight 1.5 mm neighbours spaced on the circles
/// measure 1.8 µm under the gap, and 6 mm ones 7 µm, which a retry makes
/// up.
inline constexpr double kGapSlack = 0.005;

/// How many times a command that sets stones (`gems along`) lays them out
/// again, wider, when the stones set on the surface come nearer than the
/// gap.
inline constexpr int kSpacingTries = 8;

/// The places after the point a gap is told to in the log.
inline constexpr int kGapDecimals = 3;

/// `done`, the log's line for seats cut into `metal`, called `name` in the
/// log, with what is wrong added to it if they leave metal too thin to make
/// (`geometry::thinnest_metal`): which, and how much further apart the stones
/// need to be; or that it could not be measured, for the seats are cut all
/// the same. `metal` is as it was before it was cut. A `Cancelled` if
/// `interrupt` is stopped, and no other error.
[[nodiscard]] std::expected<QString, geometry::GeometryError> with_thin_metal(
    const QString& done, const geometry::Shape& metal, const QString& name,
    std::span<const geometry::Seat> seats, const geometry::Interrupt& interrupt);

/// The argument at `index`, which the command's spec says is a `T`; one
/// that is not is a handler registered with the wrong spec, and aborts.
template <typename T>
const T& argument_at(const core::ParsedCommand& command, std::size_t index) {
    if (const auto* value = std::get_if<T>(&command.arguments.at(index).value)) {
        return *value;
    }
    qFatal("The command '%s' was registered with the wrong argument kinds", command.name.c_str());
    std::unreachable();  // qFatal does not return, which MSVC cannot see.
}

inline core::Millimetres length_at(const core::ParsedCommand& command, std::size_t index) {
    return argument_at<core::Millimetres>(command, index);
}

}  // namespace lilivy::ui::detail
