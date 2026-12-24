// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <numbers>

#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/vec.hpp"

namespace lilivy::core {

/// The four views of the viewport grid. World space is right-handed with
/// +Z up, as in jewelry CAD.
enum class StandardView : std::uint8_t {
    Top,          ///< Orthographic, looking down −Z: +X right, +Y up.
    Front,        ///< Orthographic, looking along +Y: +X right, +Z up.
    Right,        ///< Orthographic, looking along −X: +Y right, +Z up.
    Perspective,  ///< Perspective, from the front, right and above.
};

/// A viewport's camera: a target point, the camera's distance from it, and
/// its heading (yaw, about +Z) and elevation (pitch, positive looking up),
/// in radians. A yaw of 0 with a pitch of 0 looks along +X.
///
/// The distance is the zoom, for both projections: an orthographic camera
/// shows the same height at the target as a perspective one at that
/// distance. Every operation keeps the camera valid: the distance stays
/// within [`kMinDistance`, `kMaxDistance`], and orbit keeps the pitch
/// within ±`kMaxOrbitPitch`, short of the poles where the heading is lost.
/// Only `standard(StandardView::Top)` sits on a pole.
class Camera final {
public:
    /// The vertical field of view, also the scale of the orthographic views.
    static constexpr float kFieldOfView = std::numbers::pi_v<float> / 6.0F;  // 30°
    static constexpr float kMinDistance = 0.01F;                             // mm
    static constexpr float kMaxDistance = 100'000.0F;                        // mm
    static constexpr float kMaxOrbitPitch = 89.0F * std::numbers::pi_v<float> / 180.0F;

    /// The camera of `view`, looking at the origin from 100 mm.
    [[nodiscard]] static Camera standard(StandardView view) noexcept;

    /// World space to eye space.
    [[nodiscard]] Mat4 view() const noexcept;

    /// Eye space to clip space for a viewport `aspect` (width / height) wide;
    /// a ratio that is not positive and finite counts as 1. The clip planes
    /// hold the target and the box last fitted or held, from any direction,
    /// wherever the camera has moved since.
    [[nodiscard]] Mat4 projection(float aspect) const noexcept;

    /// The ray through the point at (`ndc_x`, `ndc_y`) in normalised device
    /// coordinates (+x right, +y up, both in [−1, 1] across the view) of a
    /// viewport `aspect` wide: what a click there looks along. It starts on
    /// the near clip plane, so that it meets everything the view draws at
    /// that point and nothing it clips: in front of the eye in perspective,
    /// and behind it in an orthographic view whose scene reaches past the
    /// eye. Its direction has unit length.
    [[nodiscard]] Ray ray_at(float ndc_x, float ndc_y, float aspect) const noexcept;

    /// Turns the camera about the target, `dyaw` about +Z and `dpitch` up,
    /// keeping its distance. The pitch stops at ±`kMaxOrbitPitch`.
    void orbit(float dyaw, float dpitch) noexcept;

    /// Carries the camera round the vertical line through `axis`, by `angle`,
    /// counter-clockwise from above: it sees what it saw before of a scene
    /// turned with it, wherever its target is. The pitch stays as it is, at
    /// a pole too. An angle or a place that is not finite changes nothing.
    void turn_about(Vec3 axis, float angle) noexcept;

    /// Moves the camera across its view so that what was at the target moves
    /// by (`dx`, `dy`) in normalised device coordinates of a square viewport:
    /// +x right, +y up. A viewport `aspect` wide moves it by `dx / aspect`
    /// across. This is the motion that keeps a dragged point under the
    /// cursor, exactly for the orthographic views and at the target's depth
    /// in perspective.
    void pan(float dx, float dy) noexcept;

    /// Divides the distance by `factor`: a factor above 1 zooms in. The
    /// distance stops at its limits; a factor that is not positive and finite
    /// changes nothing.
    void zoom(float factor) noexcept;

    /// Aims at the centre of `box` from the distance that shows all of it,
    /// with a margin, in a viewport `aspect` wide, keeping the heading.
    void fit(const Aabb& box, float aspect) noexcept;

    /// Makes the clip planes hold `box` from now on, without moving the
    /// camera: for a scene that changed without a new fit. `fit` does it too.
    void hold(const Aabb& box) noexcept;

    [[nodiscard]] bool is_perspective() const noexcept { return perspective_; }
    [[nodiscard]] Vec3 target() const noexcept { return target_; }
    [[nodiscard]] float distance() const noexcept { return distance_; }
    [[nodiscard]] float yaw() const noexcept { return yaw_; }
    [[nodiscard]] float pitch() const noexcept { return pitch_; }
    /// Where the camera is: `distance()` from the target, against the line
    /// of sight.
    [[nodiscard]] Vec3 eye() const noexcept;
    /// The direction that points up the picture, of unit length: square to the
    /// line of sight, and defined at the poles too.
    [[nodiscard]] Vec3 up() const noexcept;
    /// The line of sight, from the eye to the target, of unit length.
    [[nodiscard]] Vec3 forward() const noexcept;

private:
    Camera(bool perspective, float yaw, float pitch) noexcept;

    [[nodiscard]] Vec3 right() const noexcept;
    /// How far beyond the target, either way, the clip planes reach.
    [[nodiscard]] float depth_reach() const noexcept;

    bool perspective_;
    Vec3 target_{.x = 0.0F, .y = 0.0F, .z = 0.0F};
    float distance_;
    float yaw_;
    float pitch_;
    /// The sphere around the box last fitted or held, which the clip planes
    /// must hold: a point and no radius before any.
    Vec3 held_centre_{.x = 0.0F, .y = 0.0F, .z = 0.0F};
    float held_radius_ = 0.0F;
};

}  // namespace lilivy::core
