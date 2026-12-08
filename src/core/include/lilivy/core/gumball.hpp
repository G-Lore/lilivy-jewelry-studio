// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/wireframe.hpp"

namespace lilivy::core {

/// One of the world axes a gumball's handles lie along.
enum class GumballAxis : std::uint8_t { X, Y, Z };

/// What a handle does when dragged.
enum class HandleKind : std::uint8_t {
    Move,    ///< An arrow: moves along its axis.
    Rotate,  ///< A ring: turns about its axis.
    Scale,   ///< A small square on an arrow: scales uniformly about the centre.
};

/// One handle of a gumball.
struct Handle {
    HandleKind kind;
    GumballAxis axis;

    friend constexpr bool operator==(Handle lhs, Handle rhs) noexcept = default;
};

/// The unit vector of `axis`.
[[nodiscard]] Vector3 axis_vector(GumballAxis axis) noexcept;

/// How long an arrow of a gumball is drawn, in pixels, whatever the zoom.
inline constexpr float kGumballPixels = 90.0F;

/// How near a handle the cursor must be, in pixels, to take it.
inline constexpr float kHandleRadius = 6.0F;

/// One line of a gumball's drawing, and the handle it belongs to.
struct GumballLine {
    Handle handle{};
    Polyline line;
};

/// The lines of a gumball at `centre` as `camera` shows it, in a view
/// `height` pixels high: an arrow `pixels` long along each axis, with a
/// scale square halfway along it, and a ring about each axis, seven tenths
/// as wide. Its size is the same number of pixels at every zoom, at the
/// depth of `centre` in perspective.
///
/// A handle seen edge-on is left out, as it could be neither seen nor
/// dragged: an arrow (and its square) pointing nearly at the eye, a ring
/// whose plane nearly holds the line of sight. In the Top view the Z arrow
/// and the X and Y rings are left out.
[[nodiscard]] std::vector<GumballLine> gumball_lines(const Point3& centre, const Camera& camera,
                                                     float height, float pixels = kGumballPixels);

/// The handle under the cursor at (`x`, `y`) in a view `width` × `height`
/// pixels whose world-to-clip matrix is `view_projection` (pixels from the
/// top-left, as `screen_distance` counts them): the one of `lines` drawn
/// nearest it, no further than `radius`; none if none is. A scale square
/// counts as filled. Of handles within a pixel of the nearest, a scale
/// square wins over an arrow, and an arrow over a ring, so a square on an
/// arrow, and an arrow where a ring crosses it, can both be taken.
[[nodiscard]] std::optional<Handle> hit_handle(std::span<const GumballLine> lines,
                                               const Mat4& view_projection, float width,
                                               float height, float x, float y,
                                               float radius = kHandleRadius);

/// A drag of one handle of a gumball at a centre, begun where the cursor's
/// ray met the handle: what it does to the selection as the cursor moves.
///
/// The cursor is followed along the handle's own geometry: an arrow's
/// along its axis line (the point of that line nearest the cursor's ray),
/// a ring's in its plane (the angle about the axis where the ray meets
/// it), and a scale square's along its arrow's axis (the ratio of the
/// distances from the centre). A point the cursor snaps to stands in for
/// the ray: it is taken onto the axis line, or into the ring's plane, the
/// same way.
class GumballDrag final {
public:
    /// The drag of `handle` of a gumball at `centre` that begins with the
    /// cursor's ray `press`; none if that ray cannot begin one: it runs
    /// along the arrow's axis or the ring's plane, or meets a scale square's
    /// axis at the centre.
    [[nodiscard]] static std::optional<GumballDrag> start(Handle handle, const Point3& centre,
                                                          const Ray& press) noexcept;

    /// The transform of the drag with the cursor's ray at `ray`; none if
    /// the ray gives none (see `start`), or would scale by less than
    /// `kLeastScale`: the caller keeps the last one.
    [[nodiscard]] std::optional<Transform> at(const Ray& ray) const noexcept;

    /// The transform of the drag with the cursor snapped to `point`.
    [[nodiscard]] std::optional<Transform> at(const Point3& point) const noexcept;

    [[nodiscard]] Handle handle() const noexcept { return handle_; }
    [[nodiscard]] Point3 centre() const noexcept { return centre_; }

    /// The smallest scale factor a drag gives.
    static constexpr double kLeastScale = 1e-3;

private:
    GumballDrag(Handle handle, const Point3& centre, double begun) noexcept
        : handle_{handle}, centre_{centre}, begun_{begun} {}

    /// Where the cursor's ray or point is, in the handle's terms: a
    /// distance along the axis, or an angle in degrees about it.
    [[nodiscard]] std::optional<double> measure(const Ray& ray) const noexcept;
    [[nodiscard]] std::optional<double> measure(const Point3& point) const noexcept;
    /// The transform with the cursor measured at `now`.
    [[nodiscard]] std::optional<Transform> transform_to(double now) const noexcept;

    Handle handle_;
    Point3 centre_;
    double begun_;  // The measure where the drag began.
};

}  // namespace lilivy::core
