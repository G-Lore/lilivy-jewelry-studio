// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/tessellate.hpp"

#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <IMeshTools_Parameters.hxx>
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
#include <limits>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"
#include "progress.hpp"
#include "shape_access.hpp"
#include "triangulate.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

using Index = std::uint32_t;

constexpr std::size_t kMaxPositions = std::numeric_limits<Index>::max();

/// The triangles the kernel keeps on the faces of `shape`, each face counted
/// as often as it is met.
std::size_t triangles_of(const TopoDS_Shape& shape) {
    std::size_t count = 0;
    TopLoc_Location location;
    for (TopExp_Explorer faces{shape, TopAbs_FACE}; faces.More(); faces.Next()) {
        const auto& kept = BRep_Tool::Triangulation(TopoDS::Face(faces.Current()), location);
        count += kept.IsNull() ? 0 : static_cast<std::size_t>(kept->NbTriangles());
    }
    return count;
}

}  // namespace

namespace detail {

LeftOutFaces::LeftOutFaces(const TopoDS_Shape& shape, MeshedFaces meshed) {
    for (TopExp_Explorer solids{shape, TopAbs_SOLID}; solids.More(); solids.Next()) {
        // As the solid has them, whatever it is itself within the shape.
        const TopoDS_Shape solid = solids.Current().Oriented(TopAbs_FORWARD);
        for (TopExp_Explorer faces{solid, TopAbs_FACE}; faces.More(); faces.Next()) {
            const TopAbs_Orientation orientation = faces.Current().Orientation();
            if (orientation == TopAbs_INTERNAL ||
                (orientation == TopAbs_EXTERNAL && meshed == MeshedFaces::Skin)) {
                faces_.Add(faces.Current());
            }
        }
    }
}

std::expected<void, GeometryError> append_face(const TopoDS_Face& face, core::Mesh& mesh) {
    TopLoc_Location location;
    const auto& triangulation = BRep_Tool::Triangulation(face, location);
    if (triangulation.IsNull()) {
        return fail(GeometryErrorKind::KernelFailure,
                    core::marked("Message", "a face has no triangles"));
    }

    const std::size_t base = mesh.positions.size();
    if (static_cast<std::size_t>(triangulation->NbNodes()) > kMaxPositions - base) {
        return fail(GeometryErrorKind::KernelFailure,
                    core::marked("Message", "the mesh is too large"));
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

std::expected<core::Mesh, GeometryError> triangulate(const TopoDS_Shape& shape,
                                                     core::Millimetres deflection, double angular,
                                                     const Interrupt& interrupt,
                                                     MeshedFaces meshed) {
    if (auto checked = check_deflection(deflection); !checked) {
        return std::unexpected{std::move(checked).error()};
    }
    IMeshTools_Parameters parameters;
    parameters.Deflection = deflection.value();
    parameters.Angle = angular;
    parameters.InParallel = false;  // One thread of ours, not the kernel's (ADR024).
    Progress progress{interrupt};
    const BRepMesh_IncrementalMesh mesher{shape, parameters, progress.start()};
    if (interrupt.stopped()) {
        return fail(GeometryErrorKind::Cancelled,
                    core::marked("Message", "the meshing was cancelled"));
    }
    if (!mesher.IsDone()) {
        return fail(GeometryErrorKind::KernelFailure, core::marked("Message", "meshing failed"));
    }

    if (triangles_of(shape) > kTriangleCap) {
        return fail(GeometryErrorKind::InvalidArgument,
                    core::marked("Message", "the mesh would have more than %1 triangles"),
                    kTriangleCap);
    }

    core::Mesh mesh;
    const LeftOutFaces left_out{shape, meshed};
    for (TopExp_Explorer faces{shape, TopAbs_FACE}; faces.More(); faces.Next()) {
        const TopoDS_Face& face = TopoDS::Face(faces.Current());
        if (left_out.contains(face)) {
            continue;
        }
        auto appended = append_face(face, mesh);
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
