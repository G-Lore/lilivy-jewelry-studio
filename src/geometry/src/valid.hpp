// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the last step of an operation that makes
// a shape, which lets out only a shape the kernel finds valid.

#include <BRepCheck_Analyzer.hxx>
#include <TopoDS_Shape.hxx>

#include <expected>
#include <format>
#include <string_view>

#include "errors.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry::detail {

/// `made`, if the kernel finds it a valid shape; else a `KernelFailure`
/// naming it `what`. Call it inside `guarded`.
[[nodiscard]] inline std::expected<Shape, GeometryError> valid(const TopoDS_Shape& made,
                                                               std::string_view what) {
    if (made.IsNull() || !BRepCheck_Analyzer{made}.IsValid()) {
        return fail(GeometryErrorKind::KernelFailure,
                    std::format("the {} came out as an invalid shape", what));
    }
    return ShapeAccess::wrap(made);
}

}  // namespace lilivy::geometry::detail
