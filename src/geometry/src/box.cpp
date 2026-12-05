// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/box.hpp"

#include <BRepPrimAPI_MakeBox.hxx>

#include <expected>
#include <initializer_list>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {

std::expected<Shape, GeometryError> make_box(core::Millimetres size_x, core::Millimetres size_y,
                                             core::Millimetres size_z) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        for (const core::Millimetres side : {size_x, size_y, size_z}) {
            if (!detail::is_positive_length(side)) {
                return detail::not_positive("every side of a box", side);
            }
        }
        BRepPrimAPI_MakeBox maker{size_x.value(), size_y.value(), size_z.value()};
        return detail::ShapeAccess::wrap(maker.Solid());
    });
}

}  // namespace lilivy::geometry
