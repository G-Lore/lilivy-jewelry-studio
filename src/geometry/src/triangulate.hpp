// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the triangulation behind `tessellate`,
// for every operation that meshes a shape (tessellate.cpp).

#include <NCollection_Map.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>

#include <cstddef>
#include <cstdint>
#include <expected>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"

namespace lilivy::geometry::detail {

/// The kernel's own angular deflection, in radians: what `triangulate`
/// takes when given none.
inline constexpr double kKernelAngularDeflection = 0.5;

/// Which faces of a shape a mesh is made of.
enum class MeshedFaces : std::uint8_t {
    /// Those that can be seen: all but the ones inside a solid's matter.
    Seen,
    /// Of a solid, those alone that bound its matter, as a file to print takes.
    Skin,
};

/// The faces of a shape that a mesh leaves out. A boolean can leave a face
/// inside a solid, which the kernel orients internal, or on its outside,
/// external: neither bounds the matter. The internal one is hidden by it
/// (#4); the external one is a sheet there, seen like any other, and so is a
/// face of either orientation in a shell or a compound with no solid round it
/// (#36). What is seen and has no outward side winds as its surface does.
class LeftOutFaces {
public:
    LeftOutFaces(const TopoDS_Shape& shape, MeshedFaces meshed);

    /// Whether `face`, one of the shape's, is left out.
    [[nodiscard]] bool contains(const TopoDS_Face& face) const { return faces_.Contains(face); }

private:
    NCollection_Map<TopoDS_Shape, TopTools_ShapeMapHasher> faces_;
};

/// Appends to `mesh` the triangulation the kernel keeps on `face`, in model
/// space and wound outward: its nodes, in the kernel's order, then its
/// triangles. Fills no normals. A `KernelFailure` for a face that has no
/// triangulation, or once the positions would pass what an index holds.
[[nodiscard]] std::expected<void, GeometryError> append_face(const TopoDS_Face& face,
                                                             core::Mesh& mesh);

/// Fills `mesh.normals`: at each position, the mean of the right-hand
/// normals of the triangles that use it, weighted by their area; zero where
/// no triangle with an area does.
void compute_normals(core::Mesh& mesh);

/// The most triangles `triangulate` gives: more than any screen is drawn, and
/// about a gigabyte. A face that a shape names many times is meshed once, but
/// appended each time.
inline constexpr std::size_t kTriangleCap = 20'000'000;

/// Meshes `shape` to within `deflection`, and to `angular` radians between
/// the normals at neighbouring nodes of a curved face, and returns its
/// triangles, with the guarantees `tessellate` documents. The kernel keeps
/// the triangulation on the shape's faces, and the polygons of their edges
/// on it with them. More than `kTriangleCap` triangles are refused, counted
/// before they are gathered. Which faces are meshed is `meshed`'s to say.
/// `Cancelled` once `interrupt` is stopped, which
/// the kernel polls between faces and inside them, and reports to.
///
/// It calls the kernel unguarded: run it inside `detail::guarded`.
[[nodiscard]] std::expected<core::Mesh, GeometryError> triangulate(
    const TopoDS_Shape& shape, core::Millimetres deflection,
    double angular = kKernelAngularDeflection, const Interrupt& interrupt = Interrupt::never(),
    MeshedFaces meshed = MeshedFaces::Seen);

}  // namespace lilivy::geometry::detail
