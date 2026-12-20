// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the one place that includes openNURBS
// (ADR026). Every source that reads or writes a .3dm file includes this
// header, never <opennurbs.h> itself, so that the macros openNURBS needs
// before its first line are defined once, in one order.
//
// openNURBS is linked statically, PRIVATE to the geometry layer, and no
// header under include/ names one of its types. Its headers come in as
// SYSTEM includes (an imported target's are), because they are not written
// for our warning set.

#if defined(_WIN32)
// opennurbs_system.h includes <windows.h>: without NOMINMAX its min and max
// macros would break std::min and std::max in the rest of the source. It
// defines WIN32_LEAN_AND_MEAN itself, to the same (empty) value.
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
#if !defined(WIN32_LEAN_AND_MEAN)
#define WIN32_LEAN_AND_MEAN
#endif
#endif

// The static library: neither OPENNURBS_IMPORTS nor OPENNURBS_EXPORTS,
// which declare its DLL's interface, is ever defined here.
#include <opennurbs.h>

namespace lilivy::geometry::detail {

/// Starts openNURBS once per process, before its first use: `ON::Begin`,
/// which links in every class the file reader needs and locks the
/// library's constant components. Harmless to call again, from any thread.
/// `ON::End` is never called: it does nothing, and a job could still be
/// running when the process exits.
void rhino_session() noexcept;

}  // namespace lilivy::geometry::detail
