// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The `.3dm` files the Rhino reader is tested on, each written by openNURBS
// from the code here when a test runs: no `.3dm` binary is committed, so
// none is of unknown provenance (ADR026). The geometry tests take them as
// bytes; tests/fuzz/rhino_corpus.cpp writes them to files, the fuzz
// target's seed corpus and the fixtures of later tests.

#include <cstddef>
#include <string_view>
#include <vector>

namespace lilivy::geometry::rhino_fixtures {

using Bytes = std::vector<std::byte>;

/// The side of the box most fixtures hold, in the file's units, and where
/// its corner is: a cube from (0, 0, 0) to (10, 10, 10).
inline constexpr double kSide = 10.0;

/// A cube of side `kSide` (`ON_BrepBox`), in millimetres, or in inches.
[[nodiscard]] Bytes box(bool inches = false);
/// A sphere (`ON_BrepSphere`: a surface of revolution, a seam and two
/// singular trims) of radius `kSphereRadius` about the origin.
inline constexpr double kSphereRadius = 5.0;
[[nodiscard]] Bytes sphere();
/// A cylinder, capped (`ON_BrepCylinder`), of radius `kCylinderRadius` and
/// height `kCylinderHeight`, its base on z = 0.
inline constexpr double kCylinderRadius = 3.0;
inline constexpr double kCylinderHeight = 8.0;
[[nodiscard]] Bytes cylinder();
/// A square of side `kSide` on z = 0 with a round hole of radius
/// `kHoleRadius` at its centre: one trimmed plane.
inline constexpr double kHoleRadius = 2.0;
[[nodiscard]] Bytes plate_with_hole();
/// One face on a cylinder of radius `kCylinderRadius` about the z axis (a
/// surface of revolution, whose NURBS form does not follow its angle),
/// trimmed to a triangle: from the angle `kPatchFrom` to `kPatchTo` at
/// z = 0, up to `kCylinderHeight` at `kPatchTo`, and back across the face,
/// a trim of neither one angle nor one height.
inline constexpr double kPatchFrom = 0.25;
inline constexpr double kPatchTo = 1.25;
[[nodiscard]] Bytes revolved_patch();
/// A capped extrusion (`ON_Extrusion`) of the cylinder's size.
[[nodiscard]] Bytes extrusion();
/// A closed mesh of a cube of side `kSide`, its faces quads.
[[nodiscard]] Bytes mesh_cube();
/// A cubic NURBS curve of four control points.
[[nodiscard]] Bytes nurbs_curve();
/// Two instances of a block "Pair" (at y = 0 and y = `kRowStep`), each
/// holding two instances of a block "Cube" (at x = 0 and x = `kColumnStep`)
/// that holds one cube: four cubes placed.
inline constexpr double kColumnStep = 20.0;
inline constexpr double kRowStep = 50.0;
[[nodiscard]] Bytes nested_instances();
/// The plate of `plate_with_hole` in a block "Plate", and a square of side
/// `kSide` on z = 0, a mesh of one quad facing up, in a block "Square",
/// each placed once by the mirror in x = 0, the square moved `kRowStep`
/// along y: a placement that turns space inside out.
[[nodiscard]] Bytes mirrored();
/// An instance of a block "Loop" that holds an instance of itself.
[[nodiscard]] Bytes self_reference();
/// An instance of a block holding two instances of a block holding two...
/// `levels` deep, the last holding a cube: 2^levels cubes.
[[nodiscard]] Bytes fan_out(int levels);
/// An instance of a block holding an instance of a block... `levels` deep,
/// one cube at the bottom.
[[nodiscard]] Bytes chain(int levels);
/// A cube on the layer "Shank" under "Metal", coloured red by its layer.
[[nodiscard]] Bytes layered();
/// A cube named "Ring", U+202E RIGHT-TO-LEFT OVERRIDE, "gpj.exe".
[[nodiscard]] Bytes spoofed_name();
/// A cube named "Broken" whose first loop lost a trim, and one named "Good".
[[nodiscard]] Bytes invalid_brep();
/// A cube, an instance of a block linked to another file, and a point.
[[nodiscard]] Bytes leftovers();
/// A cube, and `each` of everything a report counts: points, instances of a
/// block "Setting" linked to another file, instances of a block the file
/// does not hold, and instances placed by a scale of 0.
[[nodiscard]] Bytes counted_leftovers(int each);
/// An instance of a block "Setting", linked to another file and embedded:
/// its cube held in this one too.
[[nodiscard]] Bytes embedded_link();
/// The plate of `plate_with_hole` in a block, placed once as it is and
/// `kOddPlacements` times by maps that are not invertible affine ones: a
/// scale of 0, a perspective, and one with a coefficient that is not a
/// number.
inline constexpr std::size_t kOddPlacements = 3;
[[nodiscard]] Bytes odd_placements();
/// A cube of side `kSide` whose first vertex claims a tolerance of
/// `kLooseVertex` millimetres, half its side.
inline constexpr double kLooseVertex = 5.0;
[[nodiscard]] Bytes loose_vertex();
/// The cube of `box`, grown `kNanometreGrowth` times, in a block placed
/// once as it is, in a file in nanometres: a cube of 1 mm.
inline constexpr double kNanometreGrowth = 1e5;
[[nodiscard]] Bytes nanometre_block();
/// A cube of side `kSide` whose first vertex claims a tolerance of
/// `kStretchedVertex` millimetres, in a block placed once scaled
/// `kVertexStretch` times: a vertex held to their product.
inline constexpr double kStretchedVertex = 0.01;
inline constexpr double kVertexStretch = 5.0;
[[nodiscard]] Bytes stretched_loose_vertex();
/// A flat mesh of `kHeavyCells` by `kHeavyCells` quads in a block, placed
/// `kHeavyFan` times in each of `kHeavyFan` instances of a block: as many
/// objects as `kRhinoInstanceCap` allows, but each many kilobytes, from a
/// file of less than one megabyte.
inline constexpr int kHeavyCells = 60;
inline constexpr int kHeavyFan = 100;
[[nodiscard]] Bytes heavy_instances();

/// Every fixture above, by the file name the corpus gives it.
struct Named {
    std::string_view name;
    Bytes bytes;
};
[[nodiscard]] std::vector<Named> corpus();

}  // namespace lilivy::geometry::rhino_fixtures
