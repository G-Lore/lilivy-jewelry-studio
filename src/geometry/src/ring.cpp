// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/ring.hpp"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>

#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <functional>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

#include "errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/sweep.hpp"
#include "shape_access.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

constexpr core::Vector3 kFinger{.x = 0.0, .y = 1.0, .z = 0.0};  // The ring's axis.
constexpr core::Point3 kCentre{.x = 0.0, .y = 0.0, .z = 0.0};
// Where the rail starts (the bottom), and the way it runs first.
constexpr core::Vector3 kDown{.x = 0.0, .y = 0.0, .z = -1.0};
constexpr core::Vector3 kOnward{.x = -1.0, .y = 0.0, .z = 0.0};

/// The frame of a profile at `turn` radians along the rail from the
/// bottom: on the rail, x along the finger, y straight out from it.
std::expected<core::Frame, GeometryError> frame_at(const core::RingSize& size, double turn) {
    const double radius = size.diameter().value() / 2.0;
    const core::Vector3 out{.x = (std::cos(turn) * kDown.x) + (std::sin(turn) * kOnward.x),
                            .y = 0.0,
                            .z = (std::cos(turn) * kDown.z) + (std::sin(turn) * kOnward.z)};
    // z = x × y, with x the finger (0, 1, 0) and y `out`.
    const core::Vector3 normal{.x = out.z, .y = 0.0, .z = -out.x};
    auto frame = core::Frame::make(core::Point3{.x = radius * out.x, .y = 0.0, .z = radius * out.z},
                                   normal, kFinger);
    if (!frame) {
        return detail::fail(
            GeometryErrorKind::KernelFailure,
            core::marked("Message", "the profile's place on the rail could not be found"));
    }
    return *frame;
}

/// Whether `lhs` and `rhs` are built alike: as many segments, each a line
/// where the other's is and an arc where the other's is.
bool alike(const core::ProfileOutline& lhs, const core::ProfileOutline& rhs) noexcept {
    if (lhs.segments.size() != rhs.segments.size()) {
        return false;
    }
    for (std::size_t index = 0; index < lhs.segments.size(); ++index) {
        if (lhs.segments[index].through.has_value() != rhs.segments[index].through.has_value()) {
            return false;
        }
    }
    return true;
}

core::OutlinePoint mean(const core::OutlinePoint& lhs, const core::OutlinePoint& rhs) noexcept {
    constexpr double kHalf = 0.5;
    return {.u = kHalf * (lhs.u + rhs.u), .v = kHalf * (lhs.v + rhs.v)};
}

/// Halfway from `lhs` to `rhs`, point by point; the two are `alike`.
core::ProfileOutline mean(const core::ProfileOutline& lhs, const core::ProfileOutline& rhs) {
    core::ProfileOutline between{.start = mean(lhs.start, rhs.start), .segments = {}};
    between.segments.reserve(lhs.segments.size());
    for (std::size_t index = 0; index < lhs.segments.size(); ++index) {
        const core::OutlineSegment& from = lhs.segments[index];
        const core::OutlineSegment& to = rhs.segments[index];
        std::optional<core::OutlinePoint> through;
        if (from.through.has_value() && to.through.has_value()) {
            through = mean(*from.through, *to.through);
        }
        between.segments.push_back({.end = mean(from.end, to.end), .through = through});
    }
    return between;
}

}  // namespace

std::expected<Shape, GeometryError> make_ring_rail(const core::RingSize& size) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        const gp_Ax2 placement{detail::to_gp(kCentre), gp_Dir{kFinger.x, kFinger.y, kFinger.z},
                               gp_Dir{kDown.x, kDown.y, kDown.z}};
        const gp_Circ circle{placement, size.diameter().value() / 2.0};
        return detail::ShapeAccess::wrap(
            BRepBuilderAPI_MakeWire{BRepBuilderAPI_MakeEdge{circle}.Edge()}.Wire());
    });
}

std::expected<Shape, GeometryError> make_shank(const core::RingSize& size,
                                               const core::ProfileOutline& bottom,
                                               const core::ProfileOutline& top) noexcept {
    return detail::guarded([&]() -> std::expected<Shape, GeometryError> {
        const auto profile_at = [&size](const core::ProfileOutline& outline, double turn) {
            return frame_at(size, turn).and_then([&outline](const core::Frame& frame) {
                return make_profile(outline, frame);
            });
        };
        if (bottom == top) {
            return profile_at(bottom, 0.0).and_then([](const Shape& profile) {
                constexpr double kFullTurn = 360.0;
                return revolve(profile, kCentre, kFinger, kFullTurn, true);
            });
        }
        if (!alike(bottom, top)) {
            return detail::fail(
                GeometryErrorKind::InvalidArgument,
                core::marked("Message",
                             "the bottom and top profiles must be built alike, segment for "
                             "segment: a line for a line and an arc for an arc"));
        }
        // Bottom, side, top, side, as the rail runs; it closes on the bottom.
        const core::ProfileOutline side = mean(bottom, top);
        constexpr double kQuarter = std::numbers::pi / 2.0;
        const std::array<std::reference_wrapper<const core::ProfileOutline>, 4> stations{
            bottom, side, top, side};
        std::vector<Shape> profiles;
        profiles.reserve(stations.size());
        for (std::size_t index = 0; index < stations.size(); ++index) {
            auto profile =
                profile_at(stations.at(index).get(), static_cast<double>(index) * kQuarter);
            if (!profile) {
                return std::unexpected{std::move(profile).error()};
            }
            profiles.push_back(*std::move(profile));
        }
        return make_ring_rail(size).and_then(
            [&profiles](const Shape& rail) { return sweep1(rail, profiles, true); });
    });
}

}  // namespace lilivy::geometry
