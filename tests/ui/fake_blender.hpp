// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// What the stand-in for Blender (fake_blender.cpp) and the tests that look at
// its pictures agree on.

namespace lilivy::ui::test {

/// The grey, of 255, of a picture the stand-in made with `done` of `samples`
/// samples: white once it is finished.
constexpr int grey_of(int done, int samples) noexcept { return 255 * done / samples; }

}  // namespace lilivy::ui::test
