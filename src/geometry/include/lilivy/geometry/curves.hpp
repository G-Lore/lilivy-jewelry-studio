// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <expected>
#include <span>
#include <vector>

#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

// The curves: each factory makes a wire, one or more edges joined end to
// end, with no face. Displayed, a curve has no triangles and only its
// edges (`display`). Each factory checks its inputs before the kernel is
// called and rejects, as `InvalidArgument`, a point with a coordinate that
// is not finite or is further from 0 than `kModelingExtent`, and two points
// it would join, or that must differ, closer than `kModelingTolerance`
// (tolerance.hpp): the same point.

/// The straight line from `from` to `to`.
[[nodiscard]] std::expected<Shape, GeometryError> make_line(const core::Point3& from,
                                                            const core::Point3& to) noexcept;

/// Straight lines through `points` in order, and back from the last to the
/// first if `closed`. Takes at least 2 points, or 3 if `closed`; the last
/// point of a closed one is not the first again.
[[nodiscard]] std::expected<Shape, GeometryError> make_polyline(
    std::span<const core::Point3> points, bool closed) noexcept;

/// The circle of `radius` about `centre`, in the plane normal to `normal`.
/// A normal shorter than `kModelingTolerance`, or a radius that is not
/// finite, shorter than it or longer than `kModelingExtent`, is rejected.
[[nodiscard]] std::expected<Shape, GeometryError> make_circle(const core::Point3& centre,
                                                              const core::Vector3& normal,
                                                              core::Millimetres radius) noexcept;

/// The arc of a circle from `start` through `through` to `end`. Three
/// points within `kModelingTolerance` of one line make no circle and are
/// rejected, and so are three whose circle's radius is beyond
/// `kModelingExtent`.
[[nodiscard]] std::expected<Shape, GeometryError> make_arc(const core::Point3& start,
                                                           const core::Point3& through,
                                                           const core::Point3& end) noexcept;

/// A smooth curve (a B-spline) through every one of `points`, in order;
/// if `closed`, it runs on from the last back to the first, smooth there
/// too. Takes at least 2 points, or 3 if `closed`; no point may repeat the
/// one before it, nor, if `closed`, the last the first.
[[nodiscard]] std::expected<Shape, GeometryError> make_interpolated_curve(
    std::span<const core::Point3> points, bool closed) noexcept;

/// The rectangle with opposite corners `corner` and `opposite`, its sides
/// parallel to the X and Y axes, in the plane z = `corner.z`. `opposite`
/// must lie in that plane, within `kModelingTolerance`, and each side must
/// be at least that long and at most `kModelingExtent`.
[[nodiscard]] std::expected<Shape, GeometryError> make_rectangle(
    const core::Point3& corner, const core::Point3& opposite) noexcept;

/// The most points `sample_curve` gives: a step that would need more is
/// refused.
inline constexpr std::size_t kSampleCap = 1'000'000;

/// A curve as points along it, in its own order, and whether it closes.
/// A closed curve's first point is not repeated at the end.
struct SampledCurve {
    std::vector<core::Point3> points;
    bool closed;
};

/// Whether `shape` is a curve: a wire, or an edge on its own (a wire of
/// one edge). What `sample_curve` takes; false if the kernel cannot tell.
[[nodiscard]] bool is_curve(const Shape& shape) noexcept;

/// A closed flat curve as an outline in its own plane: the plane, as a
/// frame whose origin is the mean of the outline's points, and the
/// outline in that frame's x and y, counter-clockwise about its z.
struct PlaneOutline {
    core::Frame plane = core::Frame::world();
    core::Outline outline;
};

/// The deflection `plane_outline` follows a curve to: a micrometre, far
/// below a stone's or a gap's size.
inline constexpr core::Millimetres kOutlineDeflection{0.001};

/// `curve`, a closed curve that lies in a plane, as an outline in that
/// plane (a pavé's region): each of its edges, in order, as points no
/// further than `kOutlineDeflection` from it and no more than 5° of its
/// turn apart, a straight edge as its two ends. The plane's z is the side
/// about which the outline runs counter-clockwise; its x is world X's
/// part across it, or world Y's where z is within about 26° of X.
/// `InvalidArgument` for a shape that is not a curve (`is_curve`), one
/// that is not closed, one that is not in a plane (to
/// `kModelingTolerance`), and one that encloses no area (fewer than 3
/// points, or loops that cancel out); `KernelFailure` if the kernel cannot
/// follow an edge.
[[nodiscard]] std::expected<PlaneOutline, GeometryError> plane_outline(const Shape& curve) noexcept;

/// Points along `curve` evenly spaced by length, no further apart than
/// `step` along it: from its start to its end, both included, or round a
/// closed curve once from its start. Each lies on the curve, in model
/// space. `InvalidArgument` for a shape that is not a curve (`is_curve`),
/// a step that is not finite, shorter than `kModelingTolerance` or longer
/// than `kModelingExtent`, and one that would need more than `kSampleCap`
/// points; `KernelFailure` if the kernel cannot measure the curve.
[[nodiscard]] std::expected<SampledCurve, GeometryError> sample_curve(
    const Shape& curve, core::Millimetres step) noexcept;

}  // namespace lilivy::geometry
