// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: a solid's round faces cut into slices for
// a boolean to work on, and joined back once it has (ADR034).

#include <Geom_Surface.hxx>
#include <Standard_Handle.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <vector>

namespace lilivy::geometry::detail {

/// The most a slice turns about its axis: a quarter turn, or a twelfth of a
/// face much wider than what meets it.
inline constexpr double kSliceDegrees = 90.0;
inline constexpr double kWideSliceDegrees = 30.0;

/// A rectangle of a surface's parameters, and how far along each the surface
/// comes round to where it was: 0 where it does not.
struct Rectangle {
    double u_first = 0.0;
    double u_last = 0.0;
    double v_first = 0.0;
    double v_last = 0.0;
    double u_period = 0.0;
    double v_period = 0.0;
};

/// One slice: the surface it lies on, its own, by which a boolean's result
/// is searched for what is left of it; the rectangle it takes of the
/// surface's parameters; and the face it was cut from, on a surface with
/// the same parameters.
struct Slice {
    opencascade::handle<Geom_Surface> surface;
    Rectangle within;
    TopoDS_Face whole;
};

/// A solid with its round faces in slices, and the slices.
struct SlicedShape {
    TopoDS_Shape shape;
    std::vector<Slice> slices;
};

/// A copy of `shape` with every face that turns about an axis cut along it
/// into slices: of `kWideSliceDegrees` or less if it turns in a circle
/// `wide` across or more (a ring's outside beside a bead), else of
/// `kSliceDegrees` or less; a ball's face not so wide stays whole. The same
/// solid, with more faces; `shape` itself, with no slices, if it has no such
/// face or the kernel could not cut it. The slices may come out invalid, of a
/// face with holes, and a boolean mostly takes them all the same.
///
/// The kernel looks for where two faces meet at steps that are a share of
/// each face, and starts from their edges: it misses what a small ball meets
/// of a face that runs all the way round a ring, and where two seats' walls,
/// each with one edge in the whole turn, meet. On slices, it finds both.
[[nodiscard]] SlicedShape sliced(const TopoDS_Shape& shape, double wide);

/// `shape`, which a boolean made of solids with their faces in `slices`,
/// with what is left of the slices of each face joined into one face on
/// that face's own surface. No surface or curve in space is computed again:
/// the edges between two slices go, and those left are gathered into wires.
/// It changes the edges of `shape`, which must be the caller's own, but on the
/// surfaces the boolean left: a copy of those is not known for a slice. Where
/// two holes meet in a point it may come out invalid: the caller checks.
[[nodiscard]] TopoDS_Shape rejoined(const TopoDS_Shape& shape, const std::vector<Slice>& slices);

/// Moves the holes of the faces of `shape` that lie on a surface that closes
/// on itself (a torus) into the turn of it their face's border runs in: the
/// kernel's joining of faces may leave a hole a turn away, the same place on
/// the surface but outside the border. It changes the edges of `shape`,
/// which must be the caller's own.
void settle_holes(const TopoDS_Shape& shape);

}  // namespace lilivy::geometry::detail
