// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

// The booleans: each combines solids into a new shape and leaves its inputs
// as they were. An input must be a solid, or several solids together (what
// a union of solids that do not touch makes); any other shape, such as a
// curve or a surface, is rejected as `InvalidArgument` before the kernel is
// called, naming it by its place among the inputs, counted from 1 in the
// order they are given ("input 2"; a difference's target is input 1).
//
// Faces closer than `kModelingTolerance` (tolerance.hpp) count as touching,
// unless the caller asks for `Contact::Exact`, and faces of the result that lie on one surface are
// merged where merging keeps the same solids (in OCCT 8.0.1 it does not always), so two boxes side
// by side unite into one box of six faces. A result with no solid in it is rejected as
// `InvalidArgument`. The kernel's own failures are a `KernelFailure` naming what it reported, and
// so is a result it finds invalid.
//
// The kernel runs on the calling thread: no operation here starts a thread.
// Each operation comes in two forms: one taking an `Interrupt`, which it
// polls for a stop from inside the kernel's run, ending with a `Cancelled`
// error, and reports its progress to; and one without, which is never
// stopped (`Interrupt::never()`). A cancelled operation leaves its inputs
// as they were. Run on another thread, an operation must be given shapes
// that thread owns (`isolated`, shape.hpp).

/// How near the inputs of a boolean are to meet.
enum class Contact : std::uint8_t {
    /// Closer than `kModelingTolerance`: for solids a person placed, which a
    /// hair may part.
    Touching,
    /// Where they do, to the kernel's own precision: for solids made to run
    /// well into each other. At the modeling tolerance the kernel takes
    /// what is small beside it for a touch, and loses it: a pavé's bead that
    /// meets the edge of a seat (ADR034).
    Exact
};

/// The union of `solids`, two or more.
[[nodiscard]] std::expected<Shape, GeometryError> boolean_union(
    std::span<const Shape> solids) noexcept;
[[nodiscard]] std::expected<Shape, GeometryError> boolean_union(
    std::span<const Shape> solids, const Interrupt& interrupt,
    Contact contact = Contact::Touching) noexcept;

/// What is left of `target` once every one of `tools`, one or more, is
/// taken out of it. A tool that misses the target takes nothing; tools that
/// take all of it leave nothing, which is rejected.
[[nodiscard]] std::expected<Shape, GeometryError> boolean_difference(
    const Shape& target, std::span<const Shape> tools) noexcept;
[[nodiscard]] std::expected<Shape, GeometryError> boolean_difference(
    const Shape& target, std::span<const Shape> tools, const Interrupt& interrupt,
    Contact contact = Contact::Touching) noexcept;

/// The part that `first` and `second` share. Two solids that share no
/// volume, apart or only touching, are rejected.
[[nodiscard]] std::expected<Shape, GeometryError> boolean_intersection(
    const Shape& first, const Shape& second) noexcept;
[[nodiscard]] std::expected<Shape, GeometryError> boolean_intersection(
    const Shape& first, const Shape& second, const Interrupt& interrupt,
    Contact contact = Contact::Touching) noexcept;

/// Whether each of `tools` shares volume with `solid`, in their order.
/// `within` gives each of them points inside it: one that is inside `solid`
/// too says so at once, and only a tool with none is put to the kernel's
/// intersection, met exactly (`Contact::Exact`). As many of them as tools; a
/// tool's may be empty. A tool the kernel can intersect in neither `Contact` is
/// said to share: this is asked before an operation that may manage it all the
/// same. Refused only if it is stopped.
[[nodiscard]] std::expected<std::vector<bool>, GeometryError> which_overlap(
    const Shape& solid, std::span<const Shape> tools,
    std::span<const std::vector<core::Point3>> within, const Interrupt& interrupt) noexcept;

}  // namespace lilivy::geometry
