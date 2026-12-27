// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/transform.hpp"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <Bnd_Box.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <cmath>
#include <expected>
#include <initializer_list>
#include <optional>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "shape_access.hpp"
#include "valid.hpp"

namespace lilivy::geometry {
namespace {

/// How far from 0, on any axis, `shape`'s bounding box reaches; none for
/// an empty shape. From the geometry, never a triangulation: a document's
/// shape carries its display mesh and a placed copy does not, and the two
/// reaches must be measured alike to be compared.
std::optional<double> reach_of(const TopoDS_Shape& shape) {
    Bnd_Box box;
    BRepBndLib::Add(shape, box, /*useTriangulation=*/false);
    if (box.IsVoid()) {
        return std::nullopt;
    }
    double x_min = 0.0;
    double y_min = 0.0;
    double z_min = 0.0;
    double x_max = 0.0;
    double y_max = 0.0;
    double z_max = 0.0;
    box.Get(x_min, y_min, z_min, x_max, y_max, z_max);
    return std::ranges::max({std::abs(x_min), std::abs(y_min), std::abs(z_min), std::abs(x_max),
                             std::abs(y_max), std::abs(z_max)});
}

}  // namespace

std::expected<Shape, GeometryError> transform(const Shape& shape,
                                              const core::Transform& placement) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        // A factor times a rotation (core::Transform's guarantee), which is
        // what the kernel's transform holds.
        gp_Trsf trsf;
        trsf.SetValues(placement.at(0, 0), placement.at(0, 1), placement.at(0, 2),
                       placement.at(0, 3), placement.at(1, 0), placement.at(1, 1),
                       placement.at(1, 2), placement.at(1, 3), placement.at(2, 0),
                       placement.at(2, 1), placement.at(2, 2), placement.at(2, 3));
        // Copied, so that the new geometry carries the scale itself.
        BRepBuilderAPI_Transform placed{detail::ShapeAccess::occt(shape), trsf, true};
        if (!placed.IsDone()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the shape could not be transformed"));
        }
        // Within the modeling extent, or no further out than the shape
        // already was: one made or imported past it can still come back.
        if (const auto reach = reach_of(placed.Shape())) {
            const double allowed = std::max(
                kModelingExtent.value(), reach_of(detail::ShapeAccess::occt(shape)).value_or(0.0));
            if (!(*reach <= allowed)) {
                return detail::fail(
                    GeometryErrorKind::InvalidArgument,
                    core::marked("Message",
                                 "the transformed shape would reach %1 mm from 0, beyond %2 mm"),
                    *reach, allowed);
            }
        }
        return detail::valid(placed.Shape(), core::phrase("Message", "the transformed shape"));
    });
}

}  // namespace lilivy::geometry
