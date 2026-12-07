// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <memory>

#include "lilivy/geometry/error.hpp"

namespace lilivy::geometry {

namespace detail {
struct ShapeAccess;
}  // namespace detail

/// A boundary-representation shape held by the kernel, such as a solid.
///
/// Shapes come only from this layer's operations (`make_box`, ...), so every
/// `Shape` holds a kernel shape, a moved-from one included: moving copies.
///
/// Copies are cheap and share one kernel shape, whose geometry no operation
/// here changes. Tessellation does store its triangles on the kernel's faces,
/// and different shapes can share faces (a copy, a moved placement of the
/// same solid), so two threads must not tessellate shapes that share faces
/// at the same time.
class Shape final {
public:
    Shape(const Shape&) = default;
    Shape& operator=(const Shape&) = default;
    ~Shape() = default;

    // Moving copies, so that a moved-from Shape is still a Shape and no
    // operation needs a null check: the price is one reference count. The
    // check that flags the copy runs under two names, both suppressed.
    // NOLINTBEGIN(cppcoreguidelines-rvalue-reference-param-not-moved)
    // NOLINTBEGIN(performance-move-constructor-init)
    // NOLINTBEGIN(cert-oop11-cpp)
    Shape(Shape&& other) noexcept : impl_{other.impl_} {}
    Shape& operator=(Shape&& other) noexcept {
        impl_ = other.impl_;
        return *this;
    }
    // NOLINTEND(cert-oop11-cpp)
    // NOLINTEND(performance-move-constructor-init)
    // NOLINTEND(cppcoreguidelines-rvalue-reference-param-not-moved)

private:
    struct Impl;

    explicit Shape(std::shared_ptr<const Impl> impl) noexcept;

    std::shared_ptr<const Impl> impl_;

    friend struct detail::ShapeAccess;
};

/// Whether `shape` is solids and nothing else: one solid at least, with no
/// face, edge or vertex outside them. What the booleans, fillets and
/// chamfers take; false if the kernel cannot tell.
[[nodiscard]] bool is_solids(const Shape& shape) noexcept;

/// The volume enclosed by `shape`, in cubic millimetres: never negative,
/// whichever way the shape is oriented.
[[nodiscard]] std::expected<double, GeometryError> volume(const Shape& shape) noexcept;

}  // namespace lilivy::geometry
