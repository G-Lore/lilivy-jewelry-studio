// SPDX-License-Identifier: GPL-3.0-or-later
// `make_profile`, apart from the shank it is swept into (ring.cpp): called
// within one file, the static analyzer follows the builder of each edge from
// there and misreads its reference count (a false
// clang-analyzer-cplusplus.NewDelete report, as in head.cpp).
#include "lilivy/geometry/ring.hpp"

#include <GC_MakeArcOfCircle.hxx>
#include <TopoDS_Wire.hxx>

#include <cstddef>
#include <expected>
#include <optional>
#include <utility>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/ring_profile.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "profile_wire.hpp"
#include "shape_access.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

/// Where segment `name` of a profile ends: `end`, which must be a point
/// within the modeling extent; or, for the last segment, the profile's
/// start itself, which `end` must be on, so that the wire closes.
std::expected<core::Point3, GeometryError> segment_end(const core::Message& name,
                                                       const core::Point3& end,
                                                       const std::optional<core::Point3>& start) {
    if (auto checked = detail::check_point(name, end); !checked) {
        return std::unexpected{std::move(checked).error()};
    }
    if (!start.has_value()) {
        return end;
    }
    if (detail::distance(end, *start) >= kModelingTolerance.value()) {
        return detail::fail(GeometryErrorKind::InvalidArgument,
                            core::marked("Message", "the profile must end where it starts"));
    }
    return *start;
}

/// Refuses segment `name` from `from` to `to`, through `through` if it is
/// an arc: two of its points the same, a middle point not finite, or three
/// points on one line, which make no circle.
std::expected<void, GeometryError> check_segment(const core::Message& name,
                                                 const core::Point3& from,
                                                 const std::optional<core::Point3>& through,
                                                 const core::Point3& to) {
    if (auto checked = detail::check_apart(
            core::Message{core::marked("Message", "the ends of %1"), name}, from, to);
        !checked || !through.has_value()) {
        return checked;
    }
    if (auto checked = detail::first_failure(
            {detail::check_point(name, *through),
             detail::check_apart(
                 core::Message{core::marked("Message", "the start and middle of %1"), name}, from,
                 *through),
             detail::check_apart(
                 core::Message{core::marked("Message", "the middle and end of %1"), name}, *through,
                 to)});
        !checked) {
        return checked;
    }
    if (!GC_MakeArcOfCircle{detail::to_gp(from), detail::to_gp(*through), detail::to_gp(to)}
             .IsDone()) {
        return detail::fail(GeometryErrorKind::InvalidArgument,
                            core::marked("Message", "the three points of %1 lie on one line"),
                            name);
    }
    return {};
}

}  // namespace

std::expected<Shape, GeometryError> make_profile(const core::ProfileOutline& outline,
                                                 const core::Frame& frame) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        if (outline.segments.empty()) {
            return detail::fail(GeometryErrorKind::InvalidArgument,
                                core::marked("Message", "the profile has no segments"));
        }
        const auto place = [&frame](const core::OutlinePoint& point) {
            return frame.place(core::Point3{.x = point.u, .y = point.v, .z = 0.0});
        };
        const core::Point3 start = place(outline.start);
        if (auto checked =
                detail::check_point(core::phrase("Message", "the profile's start"), start);
            !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        detail::Corners corners;
        core::Point3 from = start;
        for (std::size_t index = 0; index < outline.segments.size(); ++index) {
            const core::OutlineSegment& segment = outline.segments[index];
            const bool last = index + 1 == outline.segments.size();
            const core::Message name{core::marked("Message", "segment %1 of the profile"),
                                     index + 1};
            const auto to =
                segment_end(name, place(segment.end), last ? std::optional{start} : std::nullopt);
            if (!to) {
                return std::unexpected{to.error()};
            }
            const std::optional<core::Point3> through = segment.through.transform(place);
            if (auto checked = check_segment(name, from, through, *to); !checked) {
                return std::unexpected{std::move(checked).error()};
            }
            corners.points.push_back(from);
            corners.middles.push_back(through);
            from = *to;
        }
        const TopoDS_Wire wire = detail::wire_round(corners);
        if (wire.IsNull()) {
            return detail::fail(GeometryErrorKind::KernelFailure,
                                core::marked("Message", "the profile's edges could not be made"));
        }
        return detail::ShapeAccess::wrap(wire);
    });
}

}  // namespace lilivy::geometry
