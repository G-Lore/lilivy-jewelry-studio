// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/tessellate.hpp"

#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Poly_Triangulation.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <limits>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"
#include "triangulate.hpp"

namespace lilivy::geometry {

namespace {

using Index = std::uint32_t;

constexpr std::size_t kMaxPositions = std::numeric_limits<Index>::max();

/// Appends one face's triangles to `mesh`, in model space and wound outward.
std::expected<void, GeometryError> append_face(const TopoDS_Face& face, core::Mesh& mesh) {
    TopLoc_Location location;
    const auto& triangulation = BRep_Tool::Triangulation(face, location);
    if (triangulation.IsNull()) {
        return detail::fail(GeometryErrorKind::KernelFailure, "a face has no triangles");
    }

    const std::size_t base = mesh.positions.size();
    if (static_cast<std::size_t>(triangulation->NbNodes()) > kMaxPositions - base) {
        return detail::fail(GeometryErrorKind::KernelFailure, "the mesh is too large");
    }

    // The triangulation is stored in the face's own frame; its location
    // places it in the model.
    const gp_Trsf& placement = location.Transformation();
    for (int node = 1; node <= triangulation->NbNodes(); ++node) {
        const gp_Pnt point = triangulation->Node(node).Transformed(placement);
        mesh.positions.push_back(core::Point3{.x = point.X(), .y = point.Y(), .z = point.Z()});
    }

    // Triangles wind as the face's surface does; a reversed face winds the
    // other way within its solid, and so does every face under a mirroring
    // placement. The two together cancel.
    const bool flip = (face.Orientation() == TopAbs_REVERSED) != placement.IsNegative();
    // The kernel numbers nodes from 1. The check above keeps every
    // `base + node - 1` within an Index.
    const auto to_index = [base](int node) {
        return static_cast<Index>(base + static_cast<std::size_t>(node - 1));
    };
    for (int triangle = 1; triangle <= triangulation->NbTriangles(); ++triangle) {
        int first = 0;
        int second = 0;
        int third = 0;
        triangulation->Triangle(triangle).Get(first, second, third);
        if (flip) {
            std::swap(second, third);
        }
        mesh.triangles.push_back({to_index(first), to_index(second), to_index(third)});
    }
    return {};
}

/// Fills `mesh.normals`: at each position, the mean of the right-hand
/// normals of the triangles that use it, weighted by their area.
void compute_normals(core::Mesh& mesh) {
    const auto to_point = [](const core::Point3& point) {
        return gp_Pnt{point.x, point.y, point.z};
    };
    std::vector<gp_Vec> sums(mesh.positions.size());
    for (const auto& [first, second, third] : mesh.triangles) {
        const gp_Pnt corner = to_point(mesh.positions.at(first));
        const gp_Vec along_first{corner, to_point(mesh.positions.at(second))};
        const gp_Vec along_second{corner, to_point(mesh.positions.at(third))};
        // Its length is twice the triangle's area, which is the weight.
        const gp_Vec normal = along_first.Crossed(along_second);
        sums.at(first) += normal;
        sums.at(second) += normal;
        sums.at(third) += normal;
    }

    mesh.normals.clear();
    mesh.normals.reserve(sums.size());
    for (const gp_Vec& sum : sums) {
        // A position no triangle with an area uses keeps a zero normal.
        const double length = sum.Magnitude();
        const double scale = length > 0.0 ? 1.0 / length : 0.0;
        const auto x = static_cast<float>(sum.X() * scale);
        const auto y = static_cast<float>(sum.Y() * scale);
        const auto z = static_cast<float>(sum.Z() * scale);
        mesh.normals.push_back(core::Vec3f{.x = x, .y = y, .z = z});
    }
}

}  // namespace

namespace detail {

std::expected<core::Mesh, GeometryError> triangulate(const TopoDS_Shape& shape,
                                                     core::Millimetres deflection) {
    if (!is_positive_length(deflection)) {
        return not_positive("the deflection", deflection);
    }
    if (deflection < kDeflectionFloor) {
        return fail(GeometryErrorKind::InvalidArgument,
                    std::format("the deflection must be at least {} mm, not {}",
                                kDeflectionFloor.value(), deflection.value()));
    }
    const BRepMesh_IncrementalMesh mesher{shape, deflection.value()};
    if (!mesher.IsDone()) {
        return fail(GeometryErrorKind::KernelFailure, "meshing failed");
    }

    core::Mesh mesh;
    for (TopExp_Explorer faces{shape, TopAbs_FACE}; faces.More(); faces.Next()) {
        // An internal or external face (one a boolean leaves inside a solid,
        // or on its outside) bounds no outside, so it has no outward side
        // to wind toward: it is not part of the skin (#4).
        const TopAbs_Orientation orientation = faces.Current().Orientation();
        if (orientation == TopAbs_INTERNAL || orientation == TopAbs_EXTERNAL) {
            continue;
        }
        auto appended = append_face(TopoDS::Face(faces.Current()), mesh);
        if (!appended) {
            return std::unexpected{std::move(appended.error())};
        }
    }
    compute_normals(mesh);
    return mesh;
}

}  // namespace detail

std::expected<core::Mesh, GeometryError> tessellate(const Shape& shape,
                                                    core::Millimetres deflection) noexcept {
    return detail::guarded([&]() -> std::expected<core::Mesh, GeometryError> {
        return detail::triangulate(detail::ShapeAccess::occt(shape), deflection);
    });
}

}  // namespace lilivy::geometry
