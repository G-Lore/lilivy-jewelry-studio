// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/wireframe.hpp"

namespace lilivy::core {

/// The plane a click in a view puts a point on when it snaps to nothing:
/// through `origin`, square to `normal`, with `x_axis` (in the plane) the
/// direction the view shows to the right. Neither vector need be of unit
/// length, but neither is zero.
struct ConstructionPlane {
    Point3 origin;
    Vector3 normal;
    Vector3 x_axis;
};

/// The construction plane of `view`, through the world origin: the plane
/// the view looks straight at, XY for Top and Perspective, XZ for Front, YZ
/// for Right, its normal toward the eye.
[[nodiscard]] ConstructionPlane plane_for(StandardView view) noexcept;

/// Where `ray` meets `plane`, in front of the ray's origin or at it; none if
/// it runs along the plane, or the plane lies behind it.
[[nodiscard]] std::optional<Point3> intersect(const Ray& ray,
                                              const ConstructionPlane& plane) noexcept;

/// What a snap is to (object snaps, "Osnap").
enum class SnapKind : std::uint8_t {
    End,     ///< An end of an edge: a vertex.
    Mid,     ///< The middle of an edge, by its length.
    Centre,  ///< The centre of a circle or an arc.
    Near,    ///< The point of an edge nearest the cursor.
    Point,   ///< A vertex on no edge.
    Quad,    ///< A quadrant point of a circle or an arc.
};

/// How many kinds there are.
inline constexpr std::size_t kSnapKindCount = 6;

/// Every kind, in declaration order (the order a toolbar lists them in).
inline constexpr std::array<SnapKind, kSnapKindCount> kSnapKinds{SnapKind::End,    SnapKind::Mid,
                                                                 SnapKind::Centre, SnapKind::Near,
                                                                 SnapKind::Point,  SnapKind::Quad};

/// A set of snap kinds: those a user has turned on.
class SnapKindSet final {
public:
    /// Every kind.
    [[nodiscard]] static constexpr SnapKindSet all() noexcept { return SnapKindSet{kAll}; }
    /// No kind.
    [[nodiscard]] static constexpr SnapKindSet none() noexcept { return SnapKindSet{0}; }

    [[nodiscard]] constexpr bool contains(SnapKind kind) const noexcept {
        return (bits_ & bit(kind)) != 0;
    }

    /// Turns `kind` on or off.
    constexpr void set(SnapKind kind, bool on) noexcept {
        const unsigned mask = bit(kind);
        bits_ = static_cast<std::uint8_t>(on ? (bits_ | mask) : (bits_ & ~mask));
    }

    friend constexpr bool operator==(SnapKindSet lhs, SnapKindSet rhs) noexcept = default;

private:
    static constexpr std::uint8_t kAll = (1U << kSnapKindCount) - 1U;

    constexpr explicit SnapKindSet(std::uint8_t bits) noexcept : bits_{bits} {}

    [[nodiscard]] static constexpr std::uint8_t bit(SnapKind kind) noexcept {
        return static_cast<std::uint8_t>(1U << static_cast<unsigned>(kind));
    }

    std::uint8_t bits_;
};

/// A point a click can snap to, found in advance from the geometry (all
/// but `Near`, which depends on where the cursor is).
struct SnapCandidate {
    Point3 point;
    SnapKind kind;
};

/// The point a click snaps to, and what kind of point it is.
struct Snap {
    Point3 point;
    SnapKind kind;
};

/// What one object offers to snap to: its candidates, and its edges for
/// `Near`.
struct SnapSource {
    std::span<const SnapCandidate> candidates;
    std::span<const Polyline> lines;
};

/// Where the cursor is, in a view `width` × `height` pixels whose
/// world-to-clip matrix is `view_projection` (pixels from the top-left, as
/// `screen_distance` counts them), how far from it a snap may lie, in
/// pixels, and which kinds are on.
struct SnapQuery {
    Mat4 view_projection;
    float width{};
    float height{};
    float x{};
    float y{};
    float radius{};
    SnapKindSet enabled = SnapKindSet::all();
};

/// The snap nearest the cursor on the screen, among the candidates and the
/// `Near` points of every source, of the kinds `query` has on, no further
/// than its radius; none if there is none. Only what lies beyond the near
/// clip plane and within the view's rectangle counts, as only that is
/// drawn. Of snaps within a pixel of the
/// nearest, the kind ranked first wins, in the order End, Point, Centre,
/// Quad, Mid, Near: a vertex is also a point of its edges, and the vertex is
/// what a click there means. Hidden points snap too: a snap looks through
/// faces.
[[nodiscard]] std::optional<Snap> find_snap(std::span<const SnapSource> sources,
                                            const SnapQuery& query);

}  // namespace lilivy::core
