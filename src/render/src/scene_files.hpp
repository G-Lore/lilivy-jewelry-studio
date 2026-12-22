// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Internal to the render layer: the content of the files `write_scene`
// writes, and the write itself with a probe, for the tests.

#include <cstddef>
#include <expected>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>

#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/render/optics.hpp"
#include "lilivy/render/scene.hpp"

namespace lilivy::render::detail {

/// The version of the files' form. `render_scene.py` refuses any but the one
/// it was written for: raise both together.
inline constexpr unsigned kSceneFormat = 1;

/// The colour and the density of Blender's Volume Absorption for a gem: in
/// each channel, light falls by exp(−density × (1 − colour)) per millimetre.
/// A colourless stone has density 0.
struct Medium {
    LinearRgb colour;
    double density;
};

[[nodiscard]] Medium medium_of(core::GemMaterial material) noexcept;

/// The text of `scene.json`, every place in it taken from the centre of the
/// scene's bounds.
[[nodiscard]] std::string scene_text(const RenderScene& scene);

/// The bytes of an object's file, every number of four bytes with the lowest
/// first: the positions as floats, x, y and z; the normals likewise, if it
/// has any; and the triangles, three indices each.
///
/// The positions are taken from `origin`, which for a scene is the centre of
/// its bounds, before they lose precision: a kilometre from its origin a
/// float moves in steps of a sixteenth of a millimetre, and a ring drawn
/// there would come out jagged.
[[nodiscard]] std::string mesh_bytes(const core::Mesh& mesh, const core::Point3& origin);

/// Called before each object is written, with its place in the list, and
/// before a stop is looked for there. May be empty.
using WriteProbe = std::function<void(std::size_t)>;

[[nodiscard]] std::expected<void, SceneError> write_scene(const std::filesystem::path& folder,
                                                          const RenderScene& scene,
                                                          const std::stop_token& stop,
                                                          const WriteProbe& probe) noexcept;

}  // namespace lilivy::render::detail
