// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <expected>
#include <memory>
#include <span>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"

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
/// and its polygons on their edges, and different shapes can share faces (a
/// copy, a moved placement of the same solid). So threads share no kernel
/// shape (ADR024): a shape handed to another thread is `isolated` first, and
/// a thread touches only shapes it owns, the ones it was handed and the ones
/// it made.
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

/// How many solids `shape` holds, each counted once however often the
/// shape refers to it: 1 for a body in one piece, more for pieces that do
/// not touch, 0 for a curve or a surface, or if the kernel cannot tell.
[[nodiscard]] std::size_t solid_count(const Shape& shape) noexcept;

/// Whether each of `points` lies inside one of the solids of `shape`, in their
/// order: a point within `kModelingTolerance` of a face is not inside. With an
/// `interrupt` it can be stopped between two points; it reports no progress.
[[nodiscard]] std::expected<std::vector<bool>, GeometryError> points_inside(
    const Shape& shape, std::span<const core::Point3> points) noexcept;
[[nodiscard]] std::expected<std::vector<bool>, GeometryError> points_inside(
    const Shape& shape, std::span<const core::Point3> points, const Interrupt& interrupt) noexcept;

/// The volume enclosed by `shape`, in cubic millimetres: never negative,
/// whichever way the shape is oriented.
[[nodiscard]] std::expected<double, GeometryError> volume(const Shape& shape) noexcept;

/// A deep copy of `shape`, sharing nothing with it: every face, edge and
/// vertex is new, and so is every surface and curve under them, and it
/// holds no triangulation. What a shape is made into before it is handed
/// to another thread, on the thread that owns it: the two can then be read,
/// meshed and built on at the same time.
[[nodiscard]] std::expected<Shape, GeometryError> isolated(const Shape& shape) noexcept;

}  // namespace lilivy::geometry
