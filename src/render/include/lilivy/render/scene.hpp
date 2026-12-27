// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"

namespace lilivy::render {

// A picture to be made, and the files that tell Blender of it (ADR028): the
// meshes and a `scene.json`, which `scripts/render_scene.py` reads. The form
// of the files, and what each choice below looks like, is in
// docs/rendering.md.

/// What kind of failure making or writing a scene reports.
enum class SceneErrorKind : std::uint8_t {
    InvalidArgument,  ///< The scene, or the folder, is not one that can be rendered.
    WriteFailed,      ///< A file could not be written.
    Cancelled,        ///< A stop was requested.
};

/// Why a scene could not be made or written.
struct SceneError {
    SceneErrorKind kind = SceneErrorKind::InvalidArgument;
    /// For a person to read, in their language (`core::Message`); not stable,
    /// not for matching.
    core::Message message;
};

/// How every metal of a scene is finished.
enum class Finish : std::uint8_t {
    Polished,  ///< A mirror, but for the fine wear any metal has.
    Satin,     ///< Brushed or blasted: soft reflections.
};

/// The lights around the design, placed and sized by its bounds, so that a
/// ring and a bracelet are lit alike.
enum class Rig : std::uint8_t {
    WhiteStudio,   ///< Two softboxes over a white table.
    DarkStudio,    ///< Strips of light in a dark room.
    SoftDaylight,  ///< A bright sky and a low, warm window.
};

/// What stands behind and beneath the design.
enum class Backdrop : std::uint8_t {
    SeamlessFloor,  ///< A floor under the design that fades into the background.
    Transparent,    ///< Nothing: the picture is see-through around the design.
};

/// How long Blender works on a picture: how many samples each pixel takes.
enum class Quality : std::uint8_t {
    Draft,  ///< 32 samples.
    Good,   ///< 256 samples.
    Final,  ///< 1024 samples.
};

/// The choices that hold for every picture of a scene.
struct Look {
    Finish finish;
    Rig rig;
    Backdrop backdrop;
    Quality quality;
};

/// The surface of a metal part.
struct MetalSurface {
    core::Alloy alloy;
};

/// The surface, and the inside, of a stone.
struct GemSurface {
    core::GemMaterial material;
};

/// One thing in the picture: a mesh in millimetres, with the guarantees
/// `core::Mesh` documents, and what it is made of.
///
/// The mesh's normals decide the shading: with them the surface is smooth,
/// and without them (`normals` empty) every triangle is flat, which is how a
/// faceted stone must come.
struct RenderObject {
    core::Mesh mesh;
    std::variant<MetalSurface, GemSurface> surface;
};

/// The size of a picture in pixels: each side from `kMinSide` to `kMaxSide`.
class ImageSize final {
public:
    /// The least Blender renders: a smaller size it would quietly change.
    static constexpr std::uint32_t kMinSide = 4;
    /// 8192 squared takes Blender several gigabytes.
    static constexpr std::uint32_t kMaxSide = 8192;

    [[nodiscard]] static std::expected<ImageSize, SceneError> make(std::uint32_t width,
                                                                   std::uint32_t height);

    [[nodiscard]] constexpr std::uint32_t width() const noexcept { return width_; }
    [[nodiscard]] constexpr std::uint32_t height() const noexcept { return height_; }

private:
    constexpr ImageSize(std::uint32_t width, std::uint32_t height) noexcept
        : width_{width}, height_{height} {}

    std::uint32_t width_ = kMinSide;
    std::uint32_t height_ = kMinSide;
};

/// One picture of the scene. It frames what a viewport of the same shape
/// shows through `camera`, whose field of view is the vertical one.
struct Shot {
    core::Camera camera;
    ImageSize size;
    /// The alloy every metal part is shown in, in place of its own.
    std::optional<core::Alloy> metal;
};

/// Everything a render needs, checked: at least one object and one shot;
/// every mesh with triangles, all of whose corners it has, normals for every
/// position or none, and coordinates within `kMaxCoordinate`; a design with
/// some size; and cameras that stand somewhere.
class RenderScene final {
public:
    /// The farthest from the origin, on each axis, that a design or a camera
    /// may lie, in millimetres: a kilometre.
    static constexpr double kMaxCoordinate = 1e6;

    /// The scene of `objects`, or why it cannot be rendered. An error names
    /// an object or a shot by its place in the list, counted from 1.
    [[nodiscard]] static std::expected<RenderScene, SceneError> make(
        std::vector<RenderObject> objects, std::vector<Shot> shots, Look look);

    [[nodiscard]] const std::vector<RenderObject>& objects() const noexcept { return objects_; }
    [[nodiscard]] const std::vector<Shot>& shots() const noexcept { return shots_; }
    [[nodiscard]] const Look& look() const noexcept { return look_; }
    /// The box around every object.
    [[nodiscard]] const core::Aabb& bounds() const noexcept { return bounds_; }

private:
    RenderScene(std::vector<RenderObject> objects, std::vector<Shot> shots, Look look,
                const core::Aabb& bounds) noexcept;

    std::vector<RenderObject> objects_;
    std::vector<Shot> shots_;
    Look look_;
    core::Aabb bounds_;
};

/// Writes `scene` into `folder` for `render_scene.py`, which is to be put
/// beside it: a file `obj<n>.bin` for each object, then `scene.json`, so
/// that a folder with a `scene.json` is whole. Shot `n` renders to
/// `shot<n>.png` there, both counted from 0.
///
/// `folder` is made if it does not exist (its parent must), and is refused
/// unless it is empty: nothing in it is overwritten, and nothing of an
/// earlier render is taken for this one's. `stop` is looked at before each
/// object. A write that fails or is stopped takes its files away again, and
/// the folder too if it made it.
///
/// No text of the design's reaches the files, and their numbers are written
/// the same whatever the locale.
[[nodiscard]] std::expected<void, SceneError> write_scene(const std::filesystem::path& folder,
                                                          const RenderScene& scene,
                                                          const std::stop_token& stop) noexcept;

}  // namespace lilivy::render
