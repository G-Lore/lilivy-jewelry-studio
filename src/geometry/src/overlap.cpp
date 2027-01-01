// SPDX-License-Identifier: GPL-3.0-or-later
// `which_overlap`, apart from the booleans it asks: in one file with them,
// clang-tidy's analyzer follows a shape into the kernel's counted handles and
// takes one for freed.
#include <algorithm>
#include <cstddef>
#include <expected>
#include <span>
#include <vector>

#include "guarded.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/shape.hpp"

namespace lilivy::geometry {

namespace {

/// Whether `solid` and `tool` share volume, as the kernel's intersection has
/// it: exactly, for within the tolerance it may lose what is small, or the
/// other way if it cannot, and taken to if it can tell in neither. Refused only
/// if it is stopped.
std::expected<bool, GeometryError> meet(const Shape& solid, const Shape& tool,
                                        const Interrupt& interrupt) {
    for (const Contact contact : {Contact::Exact, Contact::Touching}) {
        const auto common = boolean_intersection(solid, tool, interrupt, contact);
        if (common) {
            return true;
        }
        if (common.error().kind == GeometryErrorKind::Cancelled) {
            return std::unexpected{common.error()};
        }
        if (common.error().kind == GeometryErrorKind::InvalidArgument) {
            return false;
        }
    }
    return true;
}

}  // namespace

std::expected<std::vector<bool>, GeometryError> which_overlap(
    const Shape& solid, std::span<const Shape> tools,
    std::span<const std::vector<core::Point3>> within, const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<std::vector<bool>, GeometryError> {
        std::vector<core::Point3> points;
        for (const std::vector<core::Point3>& each : within) {
            points.insert(points.end(), each.begin(), each.end());
        }
        auto inside = points_inside(solid, points, interrupt);
        if (!inside && inside.error().kind == GeometryErrorKind::Cancelled) {
            return std::unexpected{inside.error()};
        }
        if (!inside) {
            // Each tool is then put to the intersection.
            inside = std::vector<bool>(points.size(), false);
        }
        std::vector<bool> overlap;
        overlap.reserve(tools.size());
        auto next = inside->begin();
        for (std::size_t index = 0; index < tools.size(); ++index) {
            const auto end = next + static_cast<std::ptrdiff_t>(within[index].size());
            bool shares = std::any_of(next, end, [](bool each) { return each; });
            next = end;
            if (!shares) {
                const auto met = meet(solid, tools[index], interrupt);
                if (!met) {
                    return std::unexpected{met.error()};
                }
                shares = *met;
            }
            overlap.push_back(shares);
        }
        return overlap;
    });
}

}  // namespace lilivy::geometry
