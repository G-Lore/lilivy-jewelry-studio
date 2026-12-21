// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: where `export_print_stl` looks for a
// stop, so that a test can ask for one at any of those places (#122). The
// public entry points run with no probe.

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <span>

#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/print.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry::detail {

/// A place where an export looks for a stop, named by what comes next.
enum class PrintCheck : std::uint8_t {
    /// Before each solid is copied from the inputs.
    Copy,
    /// Before each pair whose bounding boxes meet is checked for overlap.
    Pair,
    /// Just before the kernel measures a pair's least distance: the kernel
    /// polls for the stop, and the export looks again once it returns.
    Distance,
    /// Just before the boolean that measures a pair's common volume, the
    /// same way.
    Boolean,
    /// Before each solid is meshed.
    Mesh,
    /// Before each group of overlapping solids is united
    /// (`PrintOptions::unite_overlaps`): the union polls for the stop
    /// between its steps.
    Unite,
    /// The last place, before the file is written.
    Write,
};

/// Told each place an export reaches, just before it looks there: a test
/// requests the stop from it. Empty, it is not called.
using PrintProbe = std::function<void(PrintCheck)>;

/// `export_print_stl` with `interrupt`, telling `probe` each place it looks
/// for a stop.
[[nodiscard]] std::expected<PrintReport, GeometryError> export_print_stl(
    const std::filesystem::path& path, std::span<const Shape> shapes, const PrintOptions& options,
    const Interrupt& interrupt, const PrintProbe& probe) noexcept;

}  // namespace lilivy::geometry::detail
