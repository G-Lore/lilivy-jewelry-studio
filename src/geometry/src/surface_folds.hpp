// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: where a surface folds inside itself, for
// creases.cpp, which cuts a face's mesh there. A source of its own, as
// clang's analyzer misreads the kernel's reference count where the surface is
// lent to an adaptor and given back.

#include <Geom_Surface.hxx>
#include <Standard_Handle.hxx>

#include <cstdint>
#include <vector>

namespace lilivy::geometry::detail {

/// How far beside a line a surface is asked for its normal to one side of it,
/// as a part of the range looked at: near enough that a smooth surface
/// turns by far less than a degree.
inline constexpr double kBeside = 1e-6;

/// A part of a surface, by its parameters, which may be in any period of it.
struct Patch {
    double u_first;
    double u_last;
    double v_first;
    double v_last;
};

/// A direction across a surface, along which its folds are looked for.
enum class Across : std::uint8_t { U, V };

/// Where `surface` folds along `across` inside `patch`, in order: the values
/// of that parameter at which its normal turns by more than a degree at once,
/// at one of a dozen places along the line there at least.
[[nodiscard]] std::vector<double> folds_of(const opencascade::handle<Geom_Surface>& surface,
                                           const Patch& patch, Across across);

}  // namespace lilivy::geometry::detail
