// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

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

/// The spacing a click on a construction plane rounds to ("Grid Snap"):
/// one of four, never a free length.
enum class GridStep : std::uint8_t {
    Tenth,    ///< 0.1 mm.
    Quarter,  ///< 0.25 mm.
    Half,     ///< 0.5 mm.
    One,      ///< 1 mm.
};

/// Every step, from the finest.
inline constexpr std::array<GridStep, 4> kGridSteps{GridStep::Tenth, GridStep::Quarter,
                                                    GridStep::Half, GridStep::One};

/// `step`'s length, in millimetres.
[[nodiscard]] double grid_step_length(GridStep step) noexcept;

/// `p` with its two coordinates along `plane` (from its origin, along its
/// x axis and along the axis square to it and to the normal) each rounded
/// to the nearest multiple of `step`; its distance off the plane is kept.
/// A coordinate halfway between two multiples goes to the one farther from
/// the origin.
[[nodiscard]] Point3 snap_to_grid(const Point3& p, const ConstructionPlane& plane,
                                  GridStep step) noexcept;

/// The point nearest `to` on whichever of the two lines through `from`
/// along `plane`'s axes runs nearer `to` ("Ortho"): a move from `from`
/// kept horizontal or vertical in the plane. When both are as near, the
/// line along the x axis.
[[nodiscard]] Point3 ortho(const Point3& from, const Point3& to,
                           const ConstructionPlane& plane) noexcept;

/// The construction grid: a square `2 × kGridHalfSize` mm on a side,
/// centred on the plane's origin, with a line every `kGridMinorSpacing` mm
/// each way, every `kGridMajorEvery`th of them a major line, and the two
/// through the origin the plane's axes.
inline constexpr double kGridHalfSize = 100.0;
inline constexpr double kGridMinorSpacing = 1.0;
inline constexpr int kGridMajorEvery = 10;

/// What a grid line is, which says how it is drawn.
enum class GridLineKind : std::uint8_t {
    Minor,  ///< Every millimetre.
    Major,  ///< Every ten millimetres.
    XAxis,  ///< Through the origin along the plane's x axis.
    YAxis,  ///< Through the origin along the plane's other axis.
};

/// One line of the grid, from edge to edge of its square.
struct GridLine {
    Point3 from;
    Point3 to;
    GridLineKind kind;
};

/// The lines of the grid on `plane`, grouped by kind in `GridLineKind`
/// order: every minor line, then every major line, then the x axis and
/// the y axis, one line each. Of the 201 lines each way, 180 are minor,
/// 20 major and one an axis.
[[nodiscard]] std::vector<GridLine> grid_lines(const ConstructionPlane& plane);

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
