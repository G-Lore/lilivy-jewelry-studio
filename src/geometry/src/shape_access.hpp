// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the geometry layer: the way in and out of a Shape's kernel
// shape. No public header may include this one, which is what keeps
// OpenCASCADE types out of every other layer.

#include <TopoDS_Shape.hxx>

#include <memory>
#include <utility>

#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

struct Shape::Impl {
    TopoDS_Shape shape;
};

namespace detail {

struct ShapeAccess {
    /// Wraps a kernel shape. It allocates, so call it inside `guarded`.
    [[nodiscard]] static Shape wrap(TopoDS_Shape shape) {
        auto impl = std::make_shared<Shape::Impl>(Shape::Impl{.shape = std::move(shape)});
        return Shape{std::move(impl)};
    }

    [[nodiscard]] static const TopoDS_Shape& occt(const Shape& shape) noexcept {
        return shape.impl_->shape;
    }
};

}  // namespace detail

}  // namespace lilivy::geometry
