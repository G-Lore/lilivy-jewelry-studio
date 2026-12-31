// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the check every shape read from a file
// passes before it becomes an object, whichever format it came in.

#include <TopoDS_Shape.hxx>

#include <cstddef>
#include <cstdint>
#include <optional>

#include "lilivy/core/message.hpp"

namespace lilivy::geometry::detail {

/// How deep a shape may nest: a vertex of a solid in a compound is the eighth
/// level down.
inline constexpr std::size_t kShapeNestingCap = 64;

/// How many corners a shape in a file, or the shapes of a file together, may
/// come to, each counted as often as it is met on the way down through the
/// parts that name it: as many as they take bytes, which nothing that states
/// each part once reaches, or `kFloor` for fewer. A solid of a hundred
/// thousand faces comes to about a million.
class ExpansionBudget final {
public:
    static constexpr std::uintmax_t kFloor = 20'000'000;

    explicit ExpansionBudget(std::uintmax_t bytes) noexcept;

    /// Takes what `shape` comes to, counted in time that grows with what it
    /// holds and not with what it comes to. False if more than is left, or if
    /// its parts nest deeper than `levels`: no walk of it is to start.
    [[nodiscard]] bool take(const TopoDS_Shape& shape, std::size_t levels = kShapeNestingCap);

private:
    std::uintmax_t left_;
};

/// Why `shape`, read from a file, is refused: it takes more than is left of
/// `budget`; the kernel finds it an invalid shape, or its bounding box, which
/// the kernel widens by the shape's tolerances, reaches further than
/// `kImportReach` from 0. Nothing if it is taken. The reason completes a
/// sentence whose subject is the shape. Call it inside `guarded`.
///
/// Defined out of line: clang's analyzer, following the kernel's handles
/// through it inlined into a reader, reports a release in
/// `Standard_Transient` that never happens.
[[nodiscard]] std::optional<core::Message> import_refusal(const TopoDS_Shape& shape,
                                                          ExpansionBudget& budget);

/// As above, for a shape made part by part from a file that names none twice:
/// with a budget of its own.
[[nodiscard]] std::optional<core::Message> import_refusal(const TopoDS_Shape& shape);

}  // namespace lilivy::geometry::detail
