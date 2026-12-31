// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: how many parts a STEP file places, told
// from what was parsed and before the kernel makes any (#43).

#include <STEPCAFControl_Reader.hxx>

#include <optional>

#include "lilivy/core/message.hpp"

namespace lilivy::geometry::detail {

/// Why the file `reader` has parsed is refused before its shapes are made:
/// an assembly in it holds itself, at any depth, or nests deeper than
/// `kStepNestingCap`, or it places more than `kStepInstanceCap` parts. A few
/// kilobytes can name a part twice at each of thirty levels, and the kernel
/// walks every one it comes to, recursively. The two ways a part is placed are
/// counted apart: an assembly's component, by the product its usage names or
/// the one whose shape it is drawn with, and a mapped item of a
/// representation. What they come to together is for the shapes made to tell
/// (`ExpansionBudget`). Nothing if the file is taken; an error completes
/// a sentence that names the file. Call it inside `guarded`.
[[nodiscard]] std::optional<core::Message> placement_refusal(const STEPCAFControl_Reader& reader);

/// That a file places more than `kStepInstanceCap` parts, as an error says it.
[[nodiscard]] core::Message too_many_placed();

}  // namespace lilivy::geometry::detail
