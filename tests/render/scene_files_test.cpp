// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene_files.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <locale>
#include <new>
#include <nlohmann/json.hpp>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/render/optics.hpp"
#include "lilivy/render/scene.hpp"
#include "scenes.hpp"
#include "studio.hpp"

namespace lilivy::render::detail {
namespace {

namespace fs = std::filesystem;
using core::StandardView;
using render::testing::gem;
using render::testing::kLook;
using render::testing::metal;
using render::testing::shot;

RenderScene scene_of(std::vector<RenderObject> objects, std::vector<Shot> shots,
                     Look look = kLook) {
    return RenderScene::make(std::move(objects), std::move(shots), look).value();
}

std::string content(const fs::path& path) {
    std::ifstream in{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{in}, {}};
}

// The golden files ----------------------------------------------------------

/// That `text` says what the golden file `name` does: the same structure and
/// words, and the same numbers but for their last digits, which differ from
/// one compiler's sines and logarithms to the next.
void expect_golden(const std::string& text, const std::string& name) {
    const std::string golden = content(fs::path{LILIVY_TEST_DATA_DIR} / "render" / name);
    ASSERT_FALSE(golden.empty()) << name << " is missing; the text is now:\n" << text;
    const auto expected = nlohmann::json::parse(golden).flatten();
    const auto actual = nlohmann::json::parse(text).flatten();
    ASSERT_EQ(actual.size(), expected.size()) << text;
    for (const auto& [key, value] : expected.items()) {
        SCOPED_TRACE(name + " " + key);
        ASSERT_TRUE(actual.contains(key)) << text;
        if (value.is_number()) {
            const auto number = value.get<double>();
            EXPECT_NEAR(actual.at(key).get<double>(), number,
                        1e-5 * std::max(1.0, std::abs(number)));
        } else {
            EXPECT_EQ(actual.at(key), value);
        }
    }
}

TEST(SceneText, SaysWhatTheGoldenFilesDo) {
    expect_golden(scene_text(scene_of({metal(), gem()}, {shot(StandardView::Perspective),
                                                         shot(StandardView::Top, 200, 300,
                                                              core::Alloy::Platinum950)})),
                  "white-floor.json");
    expect_golden(
        scene_text(scene_of({metal(core::Alloy::Sterling925)}, {shot(StandardView::Front)},
                            {.finish = Finish::Satin,
                             .rig = Rig::DarkStudio,
                             .backdrop = Backdrop::Transparent,
                             .quality = Quality::Draft})),
        "dark-transparent.json");
    expect_golden(
        scene_text(scene_of({gem(core::GemMaterial::Diamond)}, {shot(StandardView::Right)},
                            {.finish = Finish::Polished,
                             .rig = Rig::SoftDaylight,
                             .backdrop = Backdrop::SeamlessFloor,
                             .quality = Quality::Final})),
        "daylight-diamond.json");
}

// The numbers ---------------------------------------------------------------

/// How German writes a number: 1.234,5. Made here, since a machine need not
/// have the locale itself.
class GermanNumbers : public std::numpunct<char> {
protected:
    char do_decimal_point() const override { return ','; }
    char do_thousands_sep() const override { return '.'; }
    std::string do_grouping() const override { return "\3"; }
};

class GlobalLocale {
public:
    explicit GlobalLocale(const std::locale& locale) : before_{std::locale::global(locale)} {}
    GlobalLocale(const GlobalLocale&) = delete;
    GlobalLocale& operator=(const GlobalLocale&) = delete;
    GlobalLocale(GlobalLocale&&) = delete;
    GlobalLocale& operator=(GlobalLocale&&) = delete;
    ~GlobalLocale() { std::locale::global(before_); }

private:
    std::locale before_;
};

TEST(SceneText, IsTheSameInAGermanLocale) {
    const RenderScene scene =
        scene_of({metal(), gem()}, {shot(StandardView::Perspective, 1920, 1080)});
    const std::string before = scene_text(scene);
    const GlobalLocale german{std::locale{std::locale::classic(), new GermanNumbers}};
    EXPECT_EQ(scene_text(scene), before);
}

TEST(MediumOf, LetsThroughWhatTheOpticsSay) {
    for (const core::GemMaterialFacts& each : core::kGemMaterials) {
        SCOPED_TRACE(std::string{each.key});
        const Medium medium = medium_of(each.material);
        const Absorption expected = absorption(each.material);
        // Blender's Volume Absorption, crossed for the depth.
        const auto left = [&](double colour) {
            return std::exp(-medium.density * (1.0 - colour) * expected.depth.value());
        };
        EXPECT_NEAR(left(medium.colour.r), expected.transmitted.r, 1e-12);
        EXPECT_NEAR(left(medium.colour.g), expected.transmitted.g, 1e-12);
        EXPECT_NEAR(left(medium.colour.b), expected.transmitted.b, 1e-12);
        for (const double channel : {medium.colour.r, medium.colour.g, medium.colour.b}) {
            EXPECT_GE(channel, 0.0);
            EXPECT_LE(channel, 1.0);
        }
    }
}

// The camera ----------------------------------------------------------------

core::Point3 triple(const nlohmann::json& list) {
    return {.x = list.at(0).get<double>(),
            .y = list.at(1).get<double>(),
            .z = list.at(2).get<double>()};
}

double dot(const core::Point3& a, const core::Point3& b) {
    return (a.x * b.x) + (a.y * b.y) + (a.z * b.z);
}

struct Seen {
    double x;
    double y;
    double depth;
};

/// Where Blender's camera, as render_scene.py makes it of `shot`, puts
/// `point`, given from the centre of the design as the files' points are: in units of half the
/// picture's height and half its width, from the middle. Its field of view, or the height it shows,
/// is the picture's vertical one.
Seen seen_by_blender(const nlohmann::json& shot, const core::Point3& point) {
    const nlohmann::json& camera = shot.at("camera");
    const core::Point3 eye = triple(camera.at("eye"));
    const core::Point3 sight = triple(camera.at("sight"));
    const core::Point3 up = triple(camera.at("up"));
    const core::Point3 right{.x = (sight.y * up.z) - (sight.z * up.y),
                             .y = (sight.z * up.x) - (sight.x * up.z),
                             .z = (sight.x * up.y) - (sight.y * up.x)};
    const core::Point3 to{.x = point.x - eye.x, .y = point.y - eye.y, .z = point.z - eye.z};
    const double depth = dot(to, sight);
    const double half_height = camera.contains("fov")
                                   ? depth * std::tan(camera.at("fov").get<double>() / 2)
                                   : camera.at("height").get<double>() / 2;
    const double half_width =
        half_height * shot.at("width").get<double>() / shot.at("height").get<double>();
    return {.x = dot(to, right) / half_width, .y = dot(to, up) / half_height, .depth = depth};
}

/// `point` from the centre of the design of `scene`.
core::Point3 from_centre(const RenderScene& scene, const core::Point3& point) {
    const core::Point3 centre = centre_of(scene.bounds());
    return {.x = point.x - centre.x, .y = point.y - centre.y, .z = point.z - centre.z};
}

core::Point3 moved(const core::Point3& point, const core::Point3& by) {
    return {.x = point.x + by.x, .y = point.y + by.y, .z = point.z + by.z};
}

RenderObject moved(RenderObject object, const core::Point3& by) {
    for (core::Point3& point : object.mesh.positions) {
        point = moved(point, by);
    }
    return object;
}

TEST(SceneText, FramesAsTheViewportDoes) {
    using Size = std::array<std::uint32_t, 2>;
    for (const StandardView view :
         {StandardView::Top, StandardView::Front, StandardView::Right, StandardView::Perspective}) {
        for (const auto& [width, height] : {Size{300, 100}, Size{128, 128}, Size{100, 250}}) {
            SCOPED_TRACE(std::to_string(static_cast<int>(view)) + ", " + std::to_string(width) +
                         " x " + std::to_string(height));
            // Off the origin in every direction, so that no centre is taken for it.
            constexpr core::Point3 kPlace{.x = 7.0, .y = -5.0, .z = 40.0};
            Shot taken = shot(view, width, height);
            taken.camera.fit({.min = moved({.x = -10.0, .y = -3.0, .z = -10.0}, kPlace),
                              .max = moved({.x = 10.0, .y = 3.0, .z = 14.0}, kPlace)},
                             static_cast<float>(width) / static_cast<float>(height));
            taken.camera.pan(0.2F, -0.1F);
            const RenderScene scene =
                scene_of({moved(metal(), kPlace), moved(gem(), kPlace)}, {taken});
            const auto written = nlohmann::json::parse(scene_text(scene)).at("shots").at(0);
            const float aspect = static_cast<float>(width) / static_cast<float>(height);
            const core::Mat4 to_clip = taken.camera.projection(aspect) * taken.camera.view();
            for (const RenderObject& object : scene.objects()) {
                for (const core::Point3& corner : object.mesh.positions) {
                    const Seen blender = seen_by_blender(written, from_centre(scene, corner));
                    const core::Vec3 ours =
                        core::transform_point(to_clip, {.x = static_cast<float>(corner.x),
                                                        .y = static_cast<float>(corner.y),
                                                        .z = static_cast<float>(corner.z)});
                    EXPECT_NEAR(blender.x, static_cast<double>(ours.x), 1e-5);
                    EXPECT_NEAR(blender.y, static_cast<double>(ours.y), 1e-5);
                    EXPECT_GT(blender.depth, written.at("camera").at("near").get<double>());
                    EXPECT_LT(blender.depth, written.at("camera").at("far").get<double>());
                }
            }
        }
    }
}

// The camera's eye is not taken from single precision, whose steps near
// 900,000 are a sixteenth of a millimetre: its target there is exact.
TEST(SceneText, PlacesAPerspectiveEyeExactlyFarFromTheOrigin) {
    constexpr core::Point3 kPlace{.x = 9e5, .y = -9e5, .z = 9e5};
    // A box about its own centre, so that the target is the design's centre.
    const RenderObject design{
        .mesh = render::testing::box_mesh(moved({.x = -8.0, .y = -8.0, .z = -8.0}, kPlace),
                                          moved({.x = 8.0, .y = 8.0, .z = 8.0}, kPlace)),
        .surface = MetalSurface{core::Alloy::Gold24k}};
    Shot taken = shot(StandardView::Perspective);
    taken.camera.fit(core::bounds(design.mesh).value(), 1.5F);
    const auto camera = nlohmann::json::parse(scene_text(scene_of({design}, {taken})))
                            .at("shots")
                            .at(0)
                            .at("camera");
    const core::Point3 eye = triple(camera.at("eye"));
    const core::Point3 sight = triple(camera.at("sight"));
    const auto distance = static_cast<double>(taken.camera.distance());
    EXPECT_NEAR(eye.x + (sight.x * distance), 0.0, 1e-4);
    EXPECT_NEAR(eye.y + (sight.y * distance), 0.0, 1e-4);
    EXPECT_NEAR(eye.z + (sight.z * distance), 0.0, 1e-4);
}

// An orthographic view shows the design however far in front of its target, or
// behind it, the design lies: the viewport does.
TEST(SceneText, KeepsTheDesignBetweenTheClipPlanesOfAnOrthographicCamera) {
    for (const double y : {-9e5, -5000.0, 5000.0, 9e5}) {
        SCOPED_TRACE(y);
        Shot far_target = shot(StandardView::Front);
        far_target.camera.fit(
            {.min = {.x = -10.0, .y = y, .z = -10.0}, .max = {.x = 10.0, .y = y, .z = 14.0}}, 1.5F);
        const RenderScene scene = scene_of({metal(), gem()}, {far_target});
        const auto written = nlohmann::json::parse(scene_text(scene)).at("shots").at(0);
        const double near = written.at("camera").at("near").get<double>();
        EXPECT_GT(near, 0.0);
        for (const RenderObject& object : scene.objects()) {
            for (const core::Point3& corner : object.mesh.positions) {
                const double depth = seen_by_blender(written, from_centre(scene, corner)).depth;
                EXPECT_GT(depth, near);
                EXPECT_LT(depth, written.at("camera").at("far").get<double>());
            }
        }
    }
}

// So far from the origin that the eye and the target of a camera this close
// are one point in single precision, there is still a line of sight.
TEST(SceneText, KeepsTheLineOfSightFarFromTheOrigin) {
    Shot near = shot(StandardView::Perspective);
    near.camera.fit({.min = {.x = 9e5, .y = 9e5, .z = 9e5}, .max = {.x = 9e5, .y = 9e5, .z = 9e5}},
                    1.0F);
    const auto camera = nlohmann::json::parse(scene_text(scene_of({metal()}, {near})))
                            .at("shots")
                            .at(0)
                            .at("camera");
    const core::Point3 sight = triple(camera.at("sight"));
    EXPECT_NEAR(std::sqrt(dot(sight, sight)), 1.0, 1e-6);
    EXPECT_NEAR(dot(sight, triple(camera.at("up"))), 0.0, 1e-6);
}

// The meshes ----------------------------------------------------------------

TEST(MeshBytes, AreFloatsAndIndicesWithTheLowestByteFirst) {
    core::Mesh mesh{.positions = {{.x = 1.0, .y = -2.0, .z = 0.5}},
                    .normals = {},
                    .triangles = {{0, 1, 0x01020304}}};
    const std::string positions{"\x00\x00\x80\x3F\x00\x00\x00\xC0\x00\x00\x00\x3F", 12};
    const std::string triangles{"\x00\x00\x00\x00\x01\x00\x00\x00\x04\x03\x02\x01", 12};
    constexpr core::Point3 kOrigin{.x = 0.0, .y = 0.0, .z = 0.0};
    EXPECT_EQ(mesh_bytes(mesh, kOrigin), positions + triangles);

    mesh.normals = {{.x = 0.0F, .y = 0.0F, .z = 1.0F}};
    const std::string normals{"\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x3F", 12};
    EXPECT_EQ(mesh_bytes(mesh, kOrigin), positions + normals + triangles);
}

// A float near 900,000 moves in steps of a sixteenth: a design there must be
// brought to the centre while it is still in double precision.
TEST(MeshBytes, KeepADesignsShapeFarFromTheOrigin) {
    constexpr double kFar = 9e5;
    const auto moved = [](RenderObject object) {
        for (core::Point3& point : object.mesh.positions) {
            // A shape finer than those steps, exact in double precision.
            point = {.x = (point.x / 1024) + kFar,
                     .y = (point.y / 1024) - kFar,
                     .z = (point.z / 1024) + kFar};
        }
        return object;
    };
    RenderObject near = metal();
    for (core::Point3& point : near.mesh.positions) {
        point = {.x = point.x / 1024, .y = point.y / 1024, .z = point.z / 1024};
    }
    const RenderScene here = scene_of({near}, {shot(StandardView::Top)});
    const RenderScene there = scene_of({moved(metal())}, {shot(StandardView::Top)});
    EXPECT_EQ(mesh_bytes(there.objects().front().mesh, centre_of(there.bounds())),
              mesh_bytes(here.objects().front().mesh, centre_of(here.bounds())));
    // And the studio around it is the same one.
    const auto studio_here = nlohmann::json::parse(scene_text(here));
    const auto studio_there = nlohmann::json::parse(scene_text(there));
    EXPECT_EQ(studio_there.at("floor"), studio_here.at("floor"));
    EXPECT_EQ(studio_there.at("lights"), studio_here.at("lights"));
}

// The folder ----------------------------------------------------------------

/// A folder of the test's own, empty at first and gone at the end.
class WriteScene : public ::testing::Test {
protected:
    void SetUp() override {
        fs::remove_all(root_);
        fs::create_directories(root_);
    }
    void TearDown() override { fs::remove_all(root_); }

    [[nodiscard]] const fs::path& root() const { return root_; }

    /// The names in `folder`, sorted.
    static std::vector<std::string> names(const fs::path& folder) {
        std::vector<std::string> found;
        for (const auto& entry : fs::directory_iterator{folder}) {
            found.push_back(entry.path().filename().string());
        }
        std::ranges::sort(found);
        return found;
    }

private:
    fs::path root_ = fs::path{::testing::TempDir()} /
                     ("lilivy_scene_" +
                      std::string{::testing::UnitTest::GetInstance()->current_test_info()->name()});
};

using Names = std::vector<std::string>;

TEST_F(WriteScene, WritesTheSceneAndAFileForEachObject) {
    const RenderScene scene = scene_of({metal(), gem()}, {shot(StandardView::Top)});
    const fs::path folder = root() / "scene";
    const auto written = render::write_scene(folder, scene, {});
    ASSERT_TRUE(written.has_value()) << written.error().message.text();
    EXPECT_EQ(names(folder), (Names{"obj0.bin", "obj1.bin", "scene.json"}));
    EXPECT_EQ(content(folder / "obj0.bin"),
              mesh_bytes(scene.objects().at(0).mesh, centre_of(scene.bounds())));
    EXPECT_EQ(content(folder / "obj1.bin"),
              mesh_bytes(scene.objects().at(1).mesh, centre_of(scene.bounds())));
    EXPECT_EQ(content(folder / "scene.json"), scene_text(scene));
}

TEST_F(WriteScene, TakesAnEmptyFolderAndNoOther) {
    const RenderScene scene = scene_of({metal()}, {shot(StandardView::Top)});
    const fs::path folder = root() / "scene";
    fs::create_directory(folder);
    ASSERT_TRUE(render::write_scene(folder, scene, {}).has_value());

    // Now it holds a scene: a second one is refused, and touches nothing.
    fs::remove(folder / "scene.json");
    std::ofstream{folder / "shot0.png"} << "an earlier picture";
    const auto again = render::write_scene(folder, scene, {});
    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(again.error().kind, SceneErrorKind::InvalidArgument);
    EXPECT_EQ(names(folder), (Names{"obj0.bin", "shot0.png"}));
}

TEST_F(WriteScene, RefusesAFolderThatCannotBeMade) {
    const RenderScene scene = scene_of({metal()}, {shot(StandardView::Top)});
    std::ofstream{root() / "file"} << "not a folder";
    for (const fs::path& folder : {root() / "file", root() / "missing" / "scene", fs::path{}}) {
        SCOPED_TRACE(folder.string());
        const auto written = render::write_scene(folder, scene, {});
        ASSERT_FALSE(written.has_value());
        EXPECT_EQ(written.error().kind, SceneErrorKind::InvalidArgument);
    }
    EXPECT_EQ(content(root() / "file"), "not a folder");
}

TEST_F(WriteScene, StopsBetweenObjectsAndLeavesNothing) {
    const RenderScene scene = scene_of({metal(), gem()}, {shot(StandardView::Top)});
    const fs::path made_before = root() / "made before";
    fs::create_directory(made_before);
    for (const fs::path& folder : {root() / "scene", made_before}) {
        std::stop_source source;
        std::size_t looked = 0;
        const auto written = write_scene(folder, scene, source.get_token(), [&](std::size_t index) {
            ++looked;
            if (index == 1) {
                EXPECT_EQ(names(folder), Names{"obj0.bin"});
                source.request_stop();
            }
        });
        ASSERT_FALSE(written.has_value());
        EXPECT_EQ(written.error().kind, SceneErrorKind::Cancelled);
        EXPECT_EQ(looked, 2U);
    }
    // The folder it made is gone, and the one it was given is empty.
    EXPECT_EQ(names(root()), Names{"made before"});
    EXPECT_EQ(names(made_before), Names{});
}

TEST_F(WriteScene, ReportsAFileItCannotWriteAndLeavesNothing) {
    const RenderScene scene = scene_of({metal(), gem()}, {shot(StandardView::Top)});
    const fs::path folder = root() / "scene";
    // A folder where the second object's file should go.
    const auto written = write_scene(folder, scene, {}, [&folder](std::size_t index) {
        if (index == 1) {
            fs::create_directory(folder / "obj1.bin");
        }
    });
    ASSERT_FALSE(written.has_value());
    EXPECT_EQ(written.error().kind, SceneErrorKind::WriteFailed);
    EXPECT_EQ(written.error().message.text(), "obj1.bin cannot be written");
    EXPECT_EQ(names(root()), Names{});
}

TEST_F(WriteScene, LetsNoExceptionOut) {
    const RenderScene scene = scene_of({metal()}, {shot(StandardView::Top)});
    const auto written =
        write_scene(root() / "scene", scene, {}, [](std::size_t) { throw std::bad_alloc{}; });
    ASSERT_FALSE(written.has_value());
    EXPECT_EQ(written.error().kind, SceneErrorKind::WriteFailed);
    EXPECT_EQ(names(root()), Names{});
}

}  // namespace
}  // namespace lilivy::render::detail
