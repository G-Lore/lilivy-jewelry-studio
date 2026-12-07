// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/shape.hpp"

#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>

#include <cmath>
#include <expected>
#include <memory>
#include <utility>

#include "guarded.hpp"
#include "lilivy/geometry/error.hpp"
#include "shape_access.hpp"
#include "topology.hpp"

namespace lilivy::geometry {

Shape::Shape(std::shared_ptr<const Impl> impl) noexcept : impl_{std::move(impl)} {}

std::expected<double, GeometryError> volume(const Shape& shape) noexcept {
    return detail::guarded([&]() -> std::expected<double, GeometryError> {
        GProp_GProps properties;
        BRepGProp::VolumeProperties(detail::ShapeAccess::occt(shape), properties);
        // The kernel signs the volume by orientation: a reversed solid,
        // inside out, measures negative. What it encloses is the same.
        return std::abs(properties.Mass());
    });
}

bool is_solids(const Shape& shape) noexcept {
    return detail::guarded([&]() -> std::expected<bool, GeometryError> {
               return detail::is_solids(detail::ShapeAccess::occt(shape));
           })
        .value_or(false);
}

}  // namespace lilivy::geometry
