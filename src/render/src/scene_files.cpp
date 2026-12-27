// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene_files.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/render/optics.hpp"
#include "lilivy/render/scene.hpp"
#include "studio.hpp"

namespace lilivy::render {

namespace detail {

namespace {

// Every number goes out through std::format's "{}": the shortest text that
// reads back as the same number, and the same in every locale.

std::string text(const LinearRgb& colour) {
    return std::format("[{}, {}, {}]", colour.r, colour.g, colour.b);
}

std::string text(const core::Point3& point) {
    return std::format("[{}, {}, {}]", point.x, point.y, point.z);
}

std::string text(core::Vec3 vector) {
    return std::format("[{}, {}, {}]", vector.x, vector.y, vector.z);
}

/// The texts `each` makes of the elements of `list`, one to a line.
template <typename List, typename Text>
std::string lines(const List& list, const Text& each) {
    std::string all;
    for (const auto& element : list) {
        all += all.empty() ? "\n    " : ",\n    ";
        all += each(element);
    }
    return all;
}

/// How rough a metal's surface is, as the Principled BSDF takes it.
constexpr double roughness_of(Finish finish) noexcept {
    constexpr double kPolished = 0.05;
    constexpr double kSatin = 0.32;
    switch (finish) {
        case Finish::Polished:
            return kPolished;
        case Finish::Satin:
            return kSatin;
    }
    return kPolished;
}

/// A picture is made in batches of this many samples, all the same size,
/// between which the script can tell how far it is (ADR028).
constexpr unsigned kBatch = 32;

constexpr unsigned samples_of(Quality quality) noexcept {
    constexpr unsigned kDraftBatches = 1;
    constexpr unsigned kGoodBatches = 8;
    constexpr unsigned kFinalBatches = 32;
    switch (quality) {
        case Quality::Draft:
            return kBatch * kDraftBatches;
        case Quality::Good:
            return kBatch * kGoodBatches;
        case Quality::Final:
            return kBatch * kFinalBatches;
    }
    return kBatch * kDraftBatches;
}

std::string light_text(const Light& light) {
    return std::format(
        R"({{"position": {}, "target": {}, "size": [{}, {}], "radiance": {}, "colour": {}}})",
        text(light.position), text(light.target), light.width, light.height, light.radiance,
        text(light.colour));
}

std::string floor_text(const Floor& floor) {
    return std::format(
        R"({{"centre": {}, "solid_radius": {}, "outer_radius": {}, "colour": {}, "roughness": {}}})",
        text(floor.centre), floor.solid_radius, floor.outer_radius, text(floor.colour),
        floor.roughness);
}

std::string surface_text(const std::variant<MetalSurface, GemSurface>& surface) {
    if (const auto* metal = std::get_if<MetalSurface>(&surface)) {
        return std::format(R"("metal": {})", text(metal_colour(metal->alloy)));
    }
    const core::GemMaterial material = std::get<GemSurface>(surface).material;
    const Medium medium = medium_of(material);
    return std::format(R"("gem": {{"ior": {}, "abbe": {}, "colour": {}, "density": {}}})",
                       core::facts(material).refractive_index, abbe_number(material),
                       text(medium.colour), medium.density);
}

std::string object_text(const RenderObject& object) {
    return std::format(R"({{"positions": {}, "triangles": {}, "normals": {}, {}}})",
                       object.mesh.positions.size(), object.mesh.triangles.size(),
                       !object.mesh.normals.empty(), surface_text(object.surface));
}

/// `vector` in double precision.
core::Point3 widened(core::Vec3 vector) noexcept {
    return {.x = static_cast<double>(vector.x),
            .y = static_cast<double>(vector.y),
            .z = static_cast<double>(vector.z)};
}

/// `point` as seen from `origin`.
core::Point3 from(const core::Point3& origin, const core::Point3& point) noexcept {
    return {.x = point.x - origin.x, .y = point.y - origin.y, .z = point.z - origin.z};
}

/// The point `distance` from `start` along `direction`.
core::Point3 along(const core::Point3& start, const core::Point3& direction,
                   double distance) noexcept {
    return {.x = start.x + (direction.x * distance),
            .y = start.y + (direction.y * distance),
            .z = start.z + (direction.z * distance)};
}

/// What `camera` sees of a studio around `bounds`, placed from the centre of
/// it.
///
/// In perspective it is the viewport's camera, whose near plane lies at a
/// hundredth of its distance. An orthographic camera shows the same wherever
/// it stands along its line of sight, and the viewport draws what is behind
/// it too; Blender does not, so it is put where the whole studio is in front
/// of it, however far the camera's target is from the design.
std::string camera_text(const core::Camera& camera, const core::Aabb& bounds) {
    constexpr double kNearFraction = 0.01;
    const auto field_of_view = static_cast<double>(core::Camera::kFieldOfView);
    const auto distance = static_cast<double>(camera.distance());
    const core::Point3 target = from(centre_of(bounds), widened(camera.target()));
    const core::Point3 sight = widened(camera.forward());
    const double reach = kStudioReach * radius_of(bounds);
    const std::string axes =
        std::format(R"("sight": {}, "up": {})", text(camera.forward()), text(camera.up()));
    if (camera.is_perspective()) {
        const core::Point3 eye = along(target, sight, -distance);
        return std::format(R"({{"eye": {}, {}, "near": {}, "far": {}, "fov": {}}})", text(eye),
                           axes, distance * kNearFraction, std::hypot(eye.x, eye.y, eye.z) + reach,
                           field_of_view);
    }
    // How far the target lies beyond the design's centre, along the sight.
    const double beyond = (target.x * sight.x) + (target.y * sight.y) + (target.z * sight.z);
    return std::format(R"({{"eye": {}, {}, "near": {}, "far": {}, "height": {}}})",
                       text(along(target, sight, -(beyond + reach))), axes, reach * kNearFraction,
                       2 * reach, 2 * distance * std::tan(field_of_view / 2));
}

std::string shot_text(const Shot& shot, const core::Aabb& bounds) {
    return std::format(R"({{"width": {}, "height": {}, "metal": {}, "camera": {}}})",
                       shot.size.width(), shot.size.height(),
                       shot.metal ? text(metal_colour(*shot.metal)) : "null",
                       camera_text(shot.camera, bounds));
}

void put(std::string& bytes, std::uint32_t value) {
    constexpr unsigned kBitsPerByte = 8;
    constexpr std::uint32_t kByteMask = 0xFFU;
    for (unsigned byte = 0; byte < sizeof(value); ++byte) {
        bytes.push_back(static_cast<char>((value >> (byte * kBitsPerByte)) & kByteMask));
    }
}

void put(std::string& bytes, float value) { put(bytes, std::bit_cast<std::uint32_t>(value)); }

/// The name of the file of the object at `index`.
std::string object_file(std::size_t index) { return std::format("obj{}.bin", index); }

constexpr std::string_view kSceneFile = "scene.json";

std::unexpected<SceneError> fail(SceneErrorKind kind, core::Message message) {
    return std::unexpected{SceneError{.kind = kind, .message = std::move(message)}};
}

/// What `operation` returns, or a `WriteFailed` if it throws: a container
/// out of memory is the one thing here that does.
template <typename Operation>
std::invoke_result_t<Operation> caught(const Operation& operation) noexcept {
    try {
        return operation();
    } catch (const std::exception& error) {
        return fail(SceneErrorKind::WriteFailed, core::Message::verbatim(error.what()));
    } catch (...) {
        return fail(SceneErrorKind::WriteFailed, core::phrase("Message", "unknown exception"));
    }
}

std::expected<void, SceneError> write_file(const std::filesystem::path& folder,
                                           std::string_view name, const std::string& bytes) {
    std::ofstream out{folder / name, std::ios::binary | std::ios::trunc};
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    // Closed here, and checked: the last bytes can fail to reach the disk at
    // the close.
    out.close();
    if (!out) {
        return fail(SceneErrorKind::WriteFailed,
                    core::Message{core::marked("Message", "%1 cannot be written"), name});
    }
    return {};
}

/// Makes `folder` ready to be written in; true if it had to be made.
std::expected<bool, SceneError> prepare(const std::filesystem::path& folder) {
    std::error_code error;
    if (std::filesystem::create_directory(folder, error)) {
        return true;
    }
    if (error || !std::filesystem::is_directory(folder, error)) {
        return fail(SceneErrorKind::InvalidArgument,
                    core::phrase("Message", "the scene's folder cannot be made"));
    }
    const bool empty = std::filesystem::is_empty(folder, error);
    if (error) {
        return fail(SceneErrorKind::InvalidArgument,
                    core::phrase("Message", "the scene's folder cannot be read"));
    }
    if (!empty) {
        return fail(SceneErrorKind::InvalidArgument,
                    core::phrase("Message", "the scene's folder is not empty"));
    }
    return false;
}

std::expected<void, SceneError> write_files(const std::filesystem::path& folder,
                                            const RenderScene& scene, const std::stop_token& stop,
                                            const WriteProbe& probe) {
    for (std::size_t index = 0; index < scene.objects().size(); ++index) {
        if (probe) {
            probe(index);
        }
        if (stop.stop_requested()) {
            return fail(SceneErrorKind::Cancelled,
                        core::phrase("Message", "the scene was cancelled"));
        }
        auto written =
            write_file(folder, object_file(index),
                       mesh_bytes(scene.objects().at(index).mesh, centre_of(scene.bounds())));
        if (!written) {
            return written;
        }
    }
    return write_file(folder, kSceneFile, scene_text(scene));
}

/// Takes away what a write of `count` objects into `folder` left.
void remove_files(const std::filesystem::path& folder, std::size_t count, bool made) {
    std::error_code ignored;
    for (std::size_t index = 0; index < count; ++index) {
        std::filesystem::remove(folder / object_file(index), ignored);
    }
    std::filesystem::remove(folder / kSceneFile, ignored);
    if (made) {
        std::filesystem::remove(folder, ignored);
    }
}

}  // namespace

Medium medium_of(core::GemMaterial material) noexcept {
    // Beer and Lambert: a share t of the light left after a depth d means an
    // absorption of −ln(t) / d. std::max turns the −0 of a clear channel to 0.
    const Absorption gem = absorption(material);
    const auto absorbed = [&gem](double share) {
        return std::max(0.0, -std::log(share) / gem.depth.value());
    };
    const LinearRgb per_mm{.r = absorbed(gem.transmitted.r),
                           .g = absorbed(gem.transmitted.g),
                           .b = absorbed(gem.transmitted.b)};
    const double density = std::max({per_mm.r, per_mm.g, per_mm.b});
    if (density <= 0.0) {
        return {.colour = {.r = 1.0, .g = 1.0, .b = 1.0}, .density = 0.0};
    }
    return {.colour = {.r = 1.0 - (per_mm.r / density),
                       .g = 1.0 - (per_mm.g / density),
                       .b = 1.0 - (per_mm.b / density)},
            .density = density};
}

std::string scene_text(const RenderScene& scene) {
    const Look& look = scene.look();
    const core::Aabb& bounds = scene.bounds();
    // Everything is placed from the centre of the design (mesh_bytes).
    const core::Point3 centre = centre_of(bounds);
    const Studio studio =
        studio_for(look.rig, look.backdrop,
                   {.min = from(centre, bounds.min), .max = from(centre, bounds.max)});
    return std::format(
        R"({{
  "format": {},
  "samples": {},
  "batch": {},
  "transparent": {},
  "surroundings": {},
  "background": {},
  "floor": {},
  "lights": [{}
  ],
  "metal_roughness": {},
  "objects": [{}
  ],
  "shots": [{}
  ]
}}
)",
        kSceneFormat, samples_of(look.quality), kBatch, look.backdrop == Backdrop::Transparent,
        text(studio.surroundings), text(studio.background),
        studio.floor ? floor_text(*studio.floor) : "null", lines(studio.lights, light_text),
        roughness_of(look.finish), lines(scene.objects(), object_text),
        lines(scene.shots(), [&bounds](const Shot& shot) { return shot_text(shot, bounds); }));
}

std::string mesh_bytes(const core::Mesh& mesh, const core::Point3& origin) {
    constexpr std::size_t kBytesPerTriple = 12;
    std::string bytes;
    bytes.reserve(kBytesPerTriple *
                  (mesh.positions.size() + mesh.normals.size() + mesh.triangles.size()));
    for (const core::Point3& position : mesh.positions) {
        const core::Point3 point = from(origin, position);
        put(bytes, static_cast<float>(point.x));
        put(bytes, static_cast<float>(point.y));
        put(bytes, static_cast<float>(point.z));
    }
    for (const core::Vec3f& normal : mesh.normals) {
        put(bytes, normal.x);
        put(bytes, normal.y);
        put(bytes, normal.z);
    }
    for (const auto& [a, b, c] : mesh.triangles) {
        put(bytes, a);
        put(bytes, b);
        put(bytes, c);
    }
    return bytes;
}

std::expected<void, SceneError> write_scene(const std::filesystem::path& folder,
                                            const RenderScene& scene, const std::stop_token& stop,
                                            const WriteProbe& probe) noexcept {
    return caught([&]() -> std::expected<void, SceneError> {
        const auto made = prepare(folder);
        if (!made) {
            return std::unexpected{made.error()};
        }
        auto written = caught([&] { return write_files(folder, scene, stop, probe); });
        if (!written) {
            remove_files(folder, scene.objects().size(), *made);
        }
        return written;
    });
}

}  // namespace detail

std::expected<void, SceneError> write_scene(const std::filesystem::path& folder,
                                            const RenderScene& scene,
                                            const std::stop_token& stop) noexcept {
    return detail::write_scene(folder, scene, stop, detail::WriteProbe{});
}

}  // namespace lilivy::render
