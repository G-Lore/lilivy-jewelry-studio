// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <expected>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"

namespace lilivy::core {

/// Why a frame could not be made.
enum class FrameError : std::uint8_t {
    NotFinite,        ///< A coordinate given is infinite or NaN.
    NoNormal,         ///< The normal has no length.
    HintAlongNormal,  ///< The x hint has no part across the normal (or no length).
};

/// Where a gem sits, and which way it faces: an origin and three unit
/// axes, right-handed and at right angles. `z` is the normal of the table,
/// pointing out of it; `x` lies in the girdle plane and is the direction a
/// cut with a length measures it along.
///
/// Valid by construction: `make` refuses what cannot give three such axes,
/// so a `Frame` that exists is orthonormal.
class Frame final {
public:
    /// The frame at `origin` whose `z` is `normal` scaled to unit length
    /// and whose `x` is the part of `x_hint` across `normal`, scaled to
    /// unit length; `y` is `z × x`. Neither vector needs unit length. A hint
    /// within a billionth of its own length of the normal's line counts as
    /// along it.
    [[nodiscard]] static std::expected<Frame, FrameError> make(const Point3& origin,
                                                               const Vector3& normal,
                                                               const Vector3& x_hint) noexcept;

    /// The frame of a gem set on a surface at `point`, whose outward normal
    /// there is `normal`: `z` is the normal at unit length, so the table
    /// faces out of the surface; the origin, the girdle's centre, lies
    /// `depth` below `point` along it (a negative depth raises it); and `x`
    /// is the part of `x_hint` across the normal (as `make` takes it),
    /// turned by `angle` about `z`, counter-clockwise seen from above the
    /// table. A depth or an angle that is not finite is `NotFinite`.
    [[nodiscard]] static std::expected<Frame, FrameError> on_surface(const Point3& point,
                                                                     const Vector3& normal,
                                                                     Millimetres depth,
                                                                     const Vector3& x_hint,
                                                                     Degrees angle) noexcept;

    /// The frame of model space itself: the origin and the x, y, z axes.
    [[nodiscard]] static constexpr Frame world() noexcept {
        return Frame{Point3{.x = 0.0, .y = 0.0, .z = 0.0}, Vector3{.x = 1.0, .y = 0.0, .z = 0.0},
                     Vector3{.x = 0.0, .y = 1.0, .z = 0.0}, Vector3{.x = 0.0, .y = 0.0, .z = 1.0}};
    }

    [[nodiscard]] const Point3& origin() const noexcept { return origin_; }
    [[nodiscard]] const Vector3& x() const noexcept { return x_; }
    [[nodiscard]] const Vector3& y() const noexcept { return y_; }
    [[nodiscard]] const Vector3& z() const noexcept { return z_; }

    /// Where the point at `local` coordinates of this frame is in model
    /// space: origin + local.x · x + local.y · y + local.z · z.
    [[nodiscard]] Point3 place(const Point3& local) const noexcept;

private:
    constexpr Frame(const Point3& origin, const Vector3& x, const Vector3& y,
                    const Vector3& z) noexcept
        : origin_{origin}, x_{x}, y_{y}, z_{z} {}

    Point3 origin_;
    Vector3 x_;
    Vector3 y_;
    Vector3 z_;
};

}  // namespace lilivy::core
