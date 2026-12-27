// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the check every shape read from a file
// passes before it becomes an object, whichever format it came in.

#include <TopoDS_Shape.hxx>

#include <optional>

#include "lilivy/core/message.hpp"

namespace lilivy::geometry::detail {

/// Why `shape`, read from a file, is refused: the kernel finds it an invalid
/// shape, or its bounding box, which the kernel widens by the shape's
/// tolerances, reaches further than `kImportReach` from 0. Nothing if it is
/// taken. The reason completes a sentence whose subject is the shape. Call
/// it inside `guarded`.
///
/// Defined out of line: clang's analyzer, following the kernel's handles
/// through it inlined into a reader, reports a release in
/// `Standard_Transient` that never happens.
[[nodiscard]] std::optional<core::Message> import_refusal(const TopoDS_Shape& shape);

}  // namespace lilivy::geometry::detail
