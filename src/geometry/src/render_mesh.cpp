// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/render_mesh.hpp"

#include <BRepBuilderAPI_Copy.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Geom_Surface.hxx>
#include <IMeshTools_Parameters.hxx>
#include <Poly_Triangulation.hxx>
#include <Standard_Handle.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <gp.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Pnt2d.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <functional>
#include <numbers>
#include <optional>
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
#include "lilivy/geometry/tolerance.hpp"
#include "progress.hpp"
#include "render_mesh_checks.hpp"
#include "shape_access.hpp"
#include "triangulate.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

using detail::RenderMeshCheck;

/// How far inside a surface, as a part of its parameter's range, its normal
/// is taken for a point where it has lost one: near enough that a ball's
/// turns through a fifth of a degree, and far enough that what a file left
/// of a pole, a millionth of a millimetre, is small beside it.
constexpr double kInside = 1e-3;

/// The least sine of the angle between a surface's two derivatives for them
/// to span a plane. Where two sides of a patch run on into each other, as at
/// the corners of a dome drawn as one patch, they are parallel but for a
/// file's rounding, a millionth of a millimetre on poles a hundredth apart,
/// and which side their product points to is that rounding's.
constexpr double kLeastSine = 1e-4;

/// The error of a mesh stopped through its `Interrupt`.
std::unexpected<GeometryError> cancelled() {
    return detail::fail(GeometryErrorKind::Cancelled,
                        core::marked("Message", "the meshing was cancelled"));
}

/// Refuses options out of `render_mesh`'s range.
std::expected<void, GeometryError> check_options(const RenderMeshOptions& options) {
    if (auto checked =
            detail::first_failure({detail::check_deflection(options.deflection),
                                   detail::check_angular_deflection(options.angular_deflection)});
        !checked) {
        return checked;
    }
    if (options.angular_deflection < kRenderAngleFloor) {
        return detail::fail(
            GeometryErrorKind::InvalidArgument,
            core::marked("Message", "the angular deflection must be at least %1 degrees, not %2"),
            kRenderAngleFloor.value(), options.angular_deflection.value());
    }
    return {};
}

/// Meshes `shape`, which keeps the triangulation. The kernel polls the
/// interrupt between faces and inside them, and reports to it.
std::expected<void, GeometryError> mesh_faces(const TopoDS_Shape& shape,
                                              const RenderMeshOptions& options,
                                              const Interrupt& interrupt) {
    const double angle = options.angular_deflection.value() * std::numbers::pi / 180.0;
    IMeshTools_Parameters parameters;
    parameters.Deflection = options.deflection.value();
    parameters.Angle = angle;
    // Left alone, the kernel takes twice the angle inside a face.
    parameters.AngleInterior = angle;
    parameters.InParallel = false;  // One thread of ours, not the kernel's (ADR024).
    detail::Progress progress{interrupt};
    const BRepMesh_IncrementalMesh mesher{shape, parameters, progress.start()};
    if (interrupt.stopped()) {
        return cancelled();
    }
    if (!mesher.IsDone()) {
        return detail::fail(GeometryErrorKind::KernelFailure,
                            core::marked("Message", "meshing failed"));
    }
    return {};
}

/// One parameter of a surface over a face: where the face starts along it
/// and how far it goes.
struct Range {
    double first;
    double width;
};

/// `at`, moved a little into `range` from whichever end is nearer.
double inside(const Range& range, double at) {
    const double step = kInside * range.width;
    const double gone = at - range.first;
    return gone < range.width - gone ? at + step : at - step;
}

/// The surface of a face, which lends it, over the parameters of the face.
class Surface {
public:
    /// `nodes` is the face's triangulation, with its parameters and a node.
    Surface(const Geom_Surface& surface, const Poly_Triangulation& nodes) : surface_{surface} {
        gp_Pnt2d least = nodes.UVNode(1);
        gp_Pnt2d most = least;
        for (int node = 2; node <= nodes.NbNodes(); ++node) {
            const gp_Pnt2d at = nodes.UVNode(node);
            least = {std::min(least.X(), at.X()), std::min(least.Y(), at.Y())};
            most = {std::max(most.X(), at.X()), std::max(most.Y(), at.Y())};
        }
        u_ = {.first = least.X(), .width = most.X() - least.X()};
        v_ = {.first = least.Y(), .width = most.Y() - least.Y()};
    }

    /// The normal at (`u`, `v`), on the side the parameters give. Where the
    /// surface comes to a point, the mean of those just inside, all round
    /// it: a ball's own at its pole, a cone's axis at its apex.
    [[nodiscard]] std::optional<gp_Dir> normal(double u, double v) const {
        gp_Pnt at;
        gp_Vec along_u;
        gp_Vec along_v;
        surface_.get().D1(u, v, at, along_u, along_v);
        // A parameter over all of which the surface, at the speed it has
        // here, would go less than the modeling tolerance has stopped: the
        // product of the two derivatives would be rounding error.
        const bool u_stopped = along_u.Magnitude() * u_.width < kModelingTolerance.value();
        const bool v_stopped = along_v.Magnitude() * v_.width < kModelingTolerance.value();
        const auto beside_u = [&](int place) { return gp_Pnt2d{place_in(u_, place), v}; };
        const auto beside_v = [&](int place) { return gp_Pnt2d{u, place_in(v_, place)}; };
        if (u_stopped && is_point(at, beside_u)) {
            return round_point(
                [&](int place) { return gp_Pnt2d{place_in(u_, place), inside(v_, v)}; });
        }
        if (v_stopped && is_point(at, beside_v)) {
            return round_point(
                [&](int place) { return gp_Pnt2d{inside(u_, u), place_in(v_, place)}; });
        }
        // Stopped, but along an edge of some length: just inside it moves.
        return crossed({u_stopped ? inside(u_, u) : u, v_stopped ? inside(v_, v) : v});
    }

private:
    /// How many places to look at round a point. The kernel makes a circle of
    /// three or four spline arcs, at a speed that varies along each: a number
    /// both divide sees every arc alike, and so finds the circle's axis.
    static constexpr int kPlaces = 12;

    /// The middle of the `place`th of `kPlaces` equal parts of `range`.
    static double place_in(const Range& range, int place) {
        constexpr double kMiddle = 0.5;
        return range.first + ((place + kMiddle) * range.width / kPlaces);
    }

    /// The normal at `at` from the first derivatives, if they span a plane.
    [[nodiscard]] std::optional<gp_Dir> crossed(const gp_Pnt2d& at) const {
        gp_Pnt point;
        gp_Vec along_u;
        gp_Vec along_v;
        surface_.get().D1(at.X(), at.Y(), point, along_u, along_v);
        const gp_Vec product = along_u.Crossed(along_v);
        const double least = kLeastSine * along_u.Magnitude() * along_v.Magnitude();
        if (!(product.Magnitude() > std::max(least, gp::Resolution()))) {
            return std::nullopt;
        }
        return gp_Dir{product};
    }

    /// Whether the surface is at `at` at every one of `where`'s places.
    template <typename Where>
    [[nodiscard]] bool is_point(const gp_Pnt& at, const Where& where) const {
        for (int place = 0; place < kPlaces; ++place) {
            const gp_Pnt2d there = where(place);
            if (surface_.get().Value(there.X(), there.Y()).Distance(at) >=
                kModelingTolerance.value()) {
                return false;
            }
        }
        return true;
    }

    /// The mean of the normals at `where`'s places.
    template <typename Where>
    [[nodiscard]] std::optional<gp_Dir> round_point(const Where& where) const {
        gp_Vec sum;
        for (int place = 0; place < kPlaces; ++place) {
            if (const auto one = crossed(where(place))) {
                sum += gp_Vec{*one};
            }
        }
        // They cancel out only where the surface has no side there at all.
        return sum.Magnitude() > kLeastSine ? std::optional{gp_Dir{sum}} : std::nullopt;
    }

    std::reference_wrapper<const Geom_Surface> surface_;
    Range u_{};
    Range v_{};
};

/// Appends to `normals`, for each node of `face`'s triangulation in order,
/// the outward normal of the face's surface there, in model space; none
/// where the surface has none.
void append_surface_normals(const TopoDS_Face& face,
                            std::vector<std::optional<core::Vec3f>>& normals) {
    // The surface is lent by the face and read in place, never copied, as
    // in surface.cpp.
    TopLoc_Location location;
    const auto& triangulation = BRep_Tool::Triangulation(face, location);
    const Handle(Geom_Surface)& surface = BRep_Tool::Surface(face, location);
    if (surface.IsNull() || !triangulation->HasUVNodes() || triangulation->NbNodes() == 0) {
        normals.resize(normals.size() + static_cast<std::size_t>(triangulation->NbNodes()));
        return;
    }
    const Surface lent{*surface, *triangulation};
    const gp_Trsf& placement = location.Transformation();
    // A mirroring placement needs no turn here, unlike the triangles'
    // winding: the normal itself is mirrored, and so still points out.
    const bool reversed = face.Orientation() == TopAbs_REVERSED;
    for (int node = 1; node <= triangulation->NbNodes(); ++node) {
        const gp_Pnt2d at = triangulation->UVNode(node);
        const auto found = lent.normal(at.X(), at.Y());
        if (!found) {
            normals.emplace_back();
            continue;
        }
        gp_Dir normal = *found;
        normal.Transform(placement);
        if (reversed) {
            normal.Reverse();
        }
        normals.emplace_back(core::Vec3f{.x = static_cast<float>(normal.X()),
                                         .y = static_cast<float>(normal.Y()),
                                         .z = static_cast<float>(normal.Z())});
    }
}

/// Gives `mesh` its normals: the triangles' everywhere, then those of the
/// surfaces, one for each position or none, over them.
void shade(core::Mesh& mesh, const std::vector<std::optional<core::Vec3f>>& normals) {
    detail::compute_normals(mesh);
    for (std::size_t index = 0; index < normals.size(); ++index) {
        mesh.normals.at(index) = normals.at(index).value_or(mesh.normals.at(index));
    }
}

}  // namespace

namespace detail {

std::expected<core::Mesh, GeometryError> render_mesh(const Shape& shape,
                                                     const RenderMeshOptions& options,
                                                     const Interrupt& interrupt, std::size_t cap,
                                                     const RenderMeshProbe& probe) noexcept {
    return guarded([&]() -> std::expected<core::Mesh, GeometryError> {
        const auto stopped_at = [&](RenderMeshCheck check) {
            if (probe) {
                probe(check);
            }
            return interrupt.stopped();
        };
        if (auto checked = check_options(options); !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        if (stopped_at(RenderMeshCheck::Copy)) {
            return cancelled();
        }
        // On a copy with no triangulation: the kernel keeps a face's own
        // when its deflection will do, however coarse its angles, and what
        // it made here would stay on the document's shape.
        BRepBuilderAPI_Copy copy{ShapeAccess::occt(shape), true, false};
        const TopoDS_Shape& own = copy.Shape();
        if (probe) {
            probe(RenderMeshCheck::Mesh);
        }
        if (auto meshed = mesh_faces(own, options, interrupt); !meshed) {
            return std::unexpected{std::move(meshed).error()};
        }

        core::Mesh mesh;
        std::vector<std::optional<core::Vec3f>> normals;
        for (TopExp_Explorer found{own, TopAbs_FACE}; found.More(); found.Next()) {
            if (stopped_at(RenderMeshCheck::Face)) {
                return cancelled();
            }
            const TopoDS_Face& face = TopoDS::Face(found.Current());
            if (!bounds_an_outside(face)) {
                continue;
            }
            if (auto appended = append_face(face, mesh); !appended) {
                return std::unexpected{std::move(appended).error()};
            }
            if (mesh.triangles.size() > cap) {
                return fail(GeometryErrorKind::InvalidArgument,
                            core::marked("Message",
                                         "the shape would take more than %1 triangles: render at a "
                                         "coarser deflection or angle"),
                            cap);
            }
            append_surface_normals(face, normals);
        }
        shade(mesh, normals);
        interrupt.report(1.0);
        return mesh;
    });
}

}  // namespace detail

std::expected<core::Mesh, GeometryError> render_mesh(const Shape& shape,
                                                     const RenderMeshOptions& options,
                                                     const Interrupt& interrupt) noexcept {
    return detail::render_mesh(shape, options, interrupt, kRenderTriangleCap, {});
}

}  // namespace lilivy::geometry
