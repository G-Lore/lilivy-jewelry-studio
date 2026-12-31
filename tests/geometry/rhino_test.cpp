// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/rhino.hpp"

#include <BRepBndLib.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepGProp_Face.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <iterator>
#include <numbers>
#include <random>
#include <ranges>
#include <set>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/native.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "rhino_brep.hpp"
#include "rhino_fixtures.hpp"
#include "rhino_include.hpp"
#include "rhino_reader.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

namespace fixtures = rhino_fixtures;
using fixtures::Bytes;

constexpr double kPi = std::numbers::pi;
constexpr double kMillimetresPerInch = 25.4;
// A shape of planes alone keeps its volume to this; a curved one, its
// faces fitted or meshed, to `kCurved`, relative to the volume.
constexpr double kExact = 1e-6;
constexpr double kCurved = 1e-3;

constexpr std::string_view kName = "fixture.3dm";

std::expected<RhinoImport, GeometryError> read(const Bytes& bytes, std::string_view name = kName) {
    return detail::read_3dm(bytes, name, Interrupt::never());
}

/// What `bytes` import as, failing the test if they are refused.
RhinoImport imported(const Bytes& bytes) {
    EXPECT_FALSE(bytes.empty()) << "openNURBS wrote no fixture";
    auto result = read(bytes);
    EXPECT_TRUE(result.has_value()) << result.error().message.text();
    return result.has_value() ? std::move(result).value() : RhinoImport{};
}

/// That `result` was refused as `InvalidArgument`, naming `name` and
/// saying `what`.
void expect_refused(const std::expected<RhinoImport, GeometryError>& result, std::string_view what,
                    std::string_view name = kName) {
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind, GeometryErrorKind::InvalidArgument)
        << result.error().message.text();
    EXPECT_NE(result.error().message.text().find(name), std::string::npos)
        << result.error().message.text();
    EXPECT_NE(result.error().message.text().find(what), std::string::npos)
        << result.error().message.text();
}

double volume_of(const Shape& shape) {
    const auto enclosed = volume(shape);
    EXPECT_TRUE(enclosed.has_value()) << enclosed.error().message.text();
    return enclosed.value_or(0.0);
}

/// The area of `shape`, integrated to a relative error of `kExact`: the
/// fixed quadrature BRepGProp uses without one is off by more than that on
/// a face a circle trims.
double area_of(const Shape& shape) {
    GProp_GProps properties;
    BRepGProp::SurfaceProperties(detail::ShapeAccess::occt(shape), properties, kExact / 10.0);
    return properties.Mass();
}

/// The normal of the first face of `shape` at the middle of its
/// parameters, turned as the face is.
gp_Vec normal_of(const Shape& shape) {
    const TopExp_Explorer faces{detail::ShapeAccess::occt(shape), TopAbs_FACE};
    if (!faces.More()) {
        ADD_FAILURE() << "the shape has no face";
        return {};
    }
    const BRepGProp_Face face{TopoDS::Face(faces.Current())};
    double u_first = 0.0;
    double u_last = 0.0;
    double v_first = 0.0;
    double v_last = 0.0;
    face.Bounds(u_first, u_last, v_first, v_last);
    gp_Pnt point;
    gp_Vec normal;
    face.Normal((u_first + u_last) / 2.0, (v_first + v_last) / 2.0, point, normal);
    return normal;
}

/// The lowest corner of `shape`'s box, x and y, rounded to a millimetre.
std::pair<long, long> lowest_corner(const Shape& shape) {
    Bnd_Box box;
    BRepBndLib::Add(detail::ShapeAccess::occt(shape), box);
    double x_min = 0.0;
    double y_min = 0.0;
    double z_min = 0.0;
    double x_max = 0.0;
    double y_max = 0.0;
    double z_max = 0.0;
    box.Get(x_min, y_min, z_min, x_max, y_max, z_max);
    return {std::lround(x_min), std::lround(y_min)};
}

void expect_one_solid(const RhinoImport& read, double expected, double relative) {
    ASSERT_EQ(read.objects.size(), 1U);
    EXPECT_TRUE(is_solids(read.objects.front().shape));
    EXPECT_NEAR(volume_of(read.objects.front().shape), expected, expected * relative);
    EXPECT_TRUE(read.report.left_out.empty())
        << (read.report.left_out.empty() ? "" : read.report.left_out.front().text());
}

/// Each test's own directory, removed after it.
class RhinoFile : public ::testing::Test {
protected:
    void SetUp() override {
        const auto* const test = ::testing::UnitTest::GetInstance()->current_test_info();
        std::random_device random;
        directory_ = std::filesystem::temp_directory_path() /
                     std::format("lilivy-{}-{}", test->name(), random());
        std::filesystem::create_directories(directory_);
    }

    void TearDown() override {
        std::error_code ignored;
        std::filesystem::remove_all(directory_, ignored);
    }

    [[nodiscard]] std::filesystem::path written(std::string_view name, const Bytes& bytes) const {
        const std::filesystem::path path = directory_ / name;
        std::ofstream file{path, std::ios::binary};
        for (const std::byte byte : bytes) {
            file.put(static_cast<char>(byte));
        }
        return path;
    }

private:
    std::filesystem::path directory_;
};

// --- Shapes -------------------------------------------------------------------

TEST(Rhino, ReadsABoxAsASolid) {
    const RhinoImport box = imported(fixtures::box());
    constexpr double kVolume = fixtures::kSide * fixtures::kSide * fixtures::kSide;
    expect_one_solid(box, kVolume, kExact);
    EXPECT_EQ(box.report.breps, 1U);
    EXPECT_EQ(box.report.instances, 0U);
    EXPECT_DOUBLE_EQ(box.report.unit_scale, 1.0);
    ASSERT_FALSE(box.objects.empty());
    // Unnamed, the object is named for the file.
    EXPECT_EQ(box.objects.front().name, "fixture");
}

TEST(Rhino, ReadsASphereThroughItsSeamAndPoles) {
    const RhinoImport sphere = imported(fixtures::sphere());
    constexpr double kRadius = fixtures::kSphereRadius;
    expect_one_solid(sphere, 4.0 / 3.0 * kPi * kRadius * kRadius * kRadius, kCurved);
}

// The sphere's one face as built, before sewing, which would join a seam
// built as two edges: its seam one edge, which the face meets twice, each
// time with its own parameter curve, the face valid as it stands.
TEST(Rhino, BuildsASeamAsOneEdgeOfItsFace) {
    ON_Brep brep;
    ASSERT_NE(ON_BrepSphere(ON_Sphere{ON_3dPoint::Origin, fixtures::kSphereRadius}, &brep),
              nullptr);
    std::string failure;
    const TopoDS_Face face = detail::brep_face(brep, brep.m_F[0], ON_Xform::IdentityTransformation,
                                               kModelingTolerance.value(), failure);
    ASSERT_FALSE(face.IsNull()) << failure;
    EXPECT_TRUE(BRepCheck_Analyzer{face}.IsValid());
    int seam_uses = 0;
    for (TopExp_Explorer explorer{face, TopAbs_EDGE}; explorer.More(); explorer.Next()) {
        if (BRep_Tool::IsClosed(TopoDS::Edge(explorer.Current()), face)) {
            ++seam_uses;
        }
    }
    EXPECT_EQ(seam_uses, 2);
}

TEST(Rhino, ReadsACappedCylinder) {
    const RhinoImport cylinder = imported(fixtures::cylinder());
    constexpr double kRadius = fixtures::kCylinderRadius;
    expect_one_solid(cylinder, kPi * kRadius * kRadius * fixtures::kCylinderHeight, kCurved);
}

TEST(Rhino, ReadsAPlateWithAHole) {
    const RhinoImport plate = imported(fixtures::plate_with_hole());
    ASSERT_EQ(plate.objects.size(), 1U);
    EXPECT_FALSE(is_solids(plate.objects.front().shape));
    constexpr double kRadius = fixtures::kHoleRadius;
    const double expected = (fixtures::kSide * fixtures::kSide) - (kPi * kRadius * kRadius);
    EXPECT_NEAR(area_of(plate.objects.front().shape), expected, expected * kExact);
}

TEST(Rhino, FollowsATrimAcrossASurfaceOfRevolution) {
    const RhinoImport patch = imported(fixtures::revolved_patch());
    ASSERT_EQ(patch.objects.size(), 1U);
    EXPECT_TRUE(patch.report.left_out.empty());
    // A cylinder unrolls flat: the triangle's area is the unrolled one's.
    constexpr double kExpected = fixtures::kCylinderRadius *
                                 (fixtures::kPatchTo - fixtures::kPatchFrom) *
                                 fixtures::kCylinderHeight / 2.0;
    EXPECT_NEAR(area_of(patch.objects.front().shape), kExpected, kExpected * kCurved);
}

TEST(Rhino, ReadsACappedExtrusionThroughItsBrepForm) {
    const RhinoImport extrusion = imported(fixtures::extrusion());
    constexpr double kRadius = fixtures::kCylinderRadius;
    expect_one_solid(extrusion, kPi * kRadius * kRadius * fixtures::kCylinderHeight, kCurved);
    EXPECT_EQ(extrusion.report.extrusions, 1U);
    EXPECT_EQ(extrusion.report.breps, 0U);
}

TEST(Rhino, ScalesAFileInInchesToMillimetres) {
    const RhinoImport box = imported(fixtures::box(true));
    constexpr double kSide = fixtures::kSide * kMillimetresPerInch;
    expect_one_solid(box, kSide * kSide * kSide, kExact);
    EXPECT_DOUBLE_EQ(box.report.unit_scale, kMillimetresPerInch);
}

TEST(Rhino, ReadsAClosedMeshAsOneSolid) {
    const RhinoImport mesh = imported(fixtures::mesh_cube());
    constexpr double kVolume = fixtures::kSide * fixtures::kSide * fixtures::kSide;
    expect_one_solid(mesh, kVolume, kExact);
    EXPECT_EQ(mesh.report.meshes, 1U);
}

TEST(Rhino, ReadsACurveAsAWire) {
    const RhinoImport curve = imported(fixtures::nurbs_curve());
    ASSERT_EQ(curve.objects.size(), 1U);
    EXPECT_EQ(detail::ShapeAccess::occt(curve.objects.front().shape).ShapeType(), TopAbs_WIRE);
    EXPECT_EQ(curve.report.curves, 1U);
}

// --- Blocks -------------------------------------------------------------------

TEST(Rhino, FlattensNestedInstancesWhereTheyArePlaced) {
    const RhinoImport nested = imported(fixtures::nested_instances());
    ASSERT_EQ(nested.objects.size(), 4U);
    EXPECT_EQ(nested.report.instances, 4U);
    EXPECT_EQ(nested.report.breps, 4U);
    std::set<std::pair<long, long>> corners;
    for (const ImportedObject& object : nested.objects) {
        constexpr double kVolume = fixtures::kSide * fixtures::kSide * fixtures::kSide;
        EXPECT_NEAR(volume_of(object.shape), kVolume, kVolume * kExact);
        // Unnamed, each takes its block's name.
        EXPECT_EQ(object.name, "Cube");
        corners.insert(lowest_corner(object.shape));
    }
    const auto column = std::lround(fixtures::kColumnStep);
    const auto row = std::lround(fixtures::kRowStep);
    EXPECT_EQ(corners,
              (std::set<std::pair<long, long>>{{0, 0}, {column, 0}, {0, row}, {column, row}}));
}

TEST(Rhino, KeepsAMirroredInstanceFacingOut) {
    const RhinoImport mirrored = imported(fixtures::mirrored());
    ASSERT_EQ(mirrored.objects.size(), 2U);
    EXPECT_TRUE(mirrored.report.left_out.empty());
    const auto side = std::lround(fixtures::kSide);
    const auto row = std::lround(fixtures::kRowStep);
    for (const ImportedObject& object : mirrored.objects) {
        // Each faced up; mirrored across x = 0, each still does.
        EXPECT_GT(normal_of(object.shape).Z(), 0.0) << object.name;
        EXPECT_EQ(lowest_corner(object.shape),
                  (std::pair{-side, object.name == "Square" ? row : 0L}))
            << object.name;
    }
    const RhinoImport plate = imported(fixtures::plate_with_hole());
    ASSERT_EQ(plate.objects.size(), 1U);
    EXPECT_GT(normal_of(plate.objects.front().shape).Z(), 0.0);
}

TEST(Rhino, RefusesABlockThatHoldsItself) {
    expect_refused(read(fixtures::self_reference()), "holds an instance of itself");
}

TEST(Rhino, RefusesInstancesPlacingPastTheCapBeforeConvertingAny) {
    // 2^14 cubes from a file of a few kilobytes.
    constexpr int kLevels = 14;
    expect_refused(read(fixtures::fan_out(kLevels)), std::to_string(kRhinoInstanceCap));
}

TEST(Rhino, RefusesInstancesPlacingTooMuchGeometryBeforeConvertingAny) {
    // 10,000 placements, within the instance cap, of a mesh of 3,600 quads.
    expect_refused(
        read(fixtures::heavy_instances()),
        std::format("{} MiB of geometry", kRhinoPlacedCap / (std::uintmax_t{1024} * 1024)));
}

TEST(Rhino, RefusesBlocksNestedPastTheCap) {
    expect_refused(read(fixtures::chain(static_cast<int>(kRhinoNestingCap))),
                   std::to_string(kRhinoNestingCap));
    // One level less is read: a block in a block... with one cube.
    const RhinoImport deep = imported(fixtures::chain(static_cast<int>(kRhinoNestingCap) - 1));
    EXPECT_EQ(deep.objects.size(), 1U);
    EXPECT_EQ(deep.report.instances, 1U);
}

// --- Names, layers, what is left out ---------------------------------------

TEST(Rhino, PutsAnObjectOnItsLayersFullPathInItsColour) {
    const RhinoImport layered = imported(fixtures::layered());
    ASSERT_EQ(layered.objects.size(), 1U);
    EXPECT_EQ(layered.objects.front().layer, "Metal::Shank");
    EXPECT_EQ(layered.objects.front().colour, (core::Rgb{.red = 255, .green = 0, .blue = 0}));
}

TEST(Rhino, CleansAName) {
    const RhinoImport spoofed = imported(fixtures::spoofed_name());
    ASSERT_EQ(spoofed.objects.size(), 1U);
    EXPECT_EQ(spoofed.objects.front().name, "Ringgpj.exe");
}

TEST(Rhino, LeavesOutAnInvalidBrepAndNamesIt) {
    const RhinoImport read = imported(fixtures::invalid_brep());
    ASSERT_EQ(read.objects.size(), 1U);
    EXPECT_EQ(read.objects.front().name, "Good");
    ASSERT_EQ(read.report.left_out.size(), 1U);
    EXPECT_NE(read.report.left_out.front().text().find("Broken"), std::string::npos)
        << read.report.left_out.front().text();
}

TEST(Rhino, NamesWhatItNeverImports) {
    const RhinoImport read = imported(fixtures::leftovers());
    ASSERT_EQ(read.objects.size(), 1U);
    const auto& left_out = read.report.left_out;
    const auto mentions = [&left_out](std::string_view what) {
        return std::ranges::any_of(left_out, [what](const lilivy::core::Message& line) {
            return line.text().find(what) != std::string::npos;
        });
    };
    EXPECT_TRUE(mentions("1 point")) << left_out.size();
    EXPECT_TRUE(mentions("\"Setting\"")) << left_out.size();
}

// The status bar shows these lines: one of a thing is told as one (#155).
TEST(Rhino, CountsWhatItLeavesOutInWordsThatAgree) {
    const auto lines = [](int each) {
        const RhinoImport read = imported(fixtures::counted_leftovers(each));
        std::vector<std::string> said;
        std::ranges::transform(read.report.left_out, std::back_inserter(said),
                               [](const lilivy::core::Message& line) { return line.text(); });
        return said;
    };
    EXPECT_EQ(
        lines(1),
        (std::vector<std::string>{
            "1 point, which is never imported",
            R"(block "Setting" (1 instance), which is linked to another file, which is not read)",
            "1 instance of a block the file does not hold",
            "1 instance placed by a map that is not an invertible affine one"}));
    EXPECT_EQ(
        lines(2),
        (std::vector<std::string>{
            "2 points, which are never imported",
            R"(block "Setting" (2 instances), which is linked to another file, which is not read)",
            "2 instances of a block the file does not hold",
            "2 instances placed by a map that is not an invertible affine one"}));
}

TEST(Rhino, ReadsABlockLinkedAndEmbeddedFromThisFile) {
    const RhinoImport read = imported(fixtures::embedded_link());
    ASSERT_EQ(read.objects.size(), 1U);
    EXPECT_EQ(read.report.instances, 1U);
    EXPECT_TRUE(read.report.left_out.empty())
        << (read.report.left_out.empty() ? "" : read.report.left_out.front().text());
}

TEST(Rhino, LeavesOutAnInstancePlacedByAMapThatIsNotAffine) {
    const RhinoImport read = imported(fixtures::odd_placements());
    ASSERT_EQ(read.objects.size(), 1U);
    const std::string expected =
        std::format("{} instances placed by a map that is not an invertible affine one",
                    fixtures::kOddPlacements);
    EXPECT_TRUE(
        std::ranges::contains(read.report.left_out, expected,
                              [](const lilivy::core::Message& line) { return line.text(); }))
        << (read.report.left_out.empty() ? "" : read.report.left_out.front().text());
}

TEST(Rhino, PlacesAnInstanceInAFileOfTinyUnits) {
    // The unit's scale is no instance's: a 1 mm bead drawn in nanometres.
    const RhinoImport read = imported(fixtures::nanometre_block());
    ASSERT_EQ(read.objects.size(), 1U);
    EXPECT_EQ(read.report.instances, 1U);
    EXPECT_NEAR(volume_of(read.objects.front().shape), 1.0, kExact);
}

TEST(Rhino, HoldsAVertexToItsToleranceAsItsInstanceScalesIt) {
    const RhinoImport read = imported(fixtures::stretched_loose_vertex());
    ASSERT_EQ(read.objects.size(), 1U);
    const TopoDS_Shape& shape = detail::ShapeAccess::occt(read.objects.front().shape);
    constexpr double kHeld = fixtures::kStretchedVertex * fixtures::kVertexStretch;
    EXPECT_NEAR(BRep_Tool::MaxTolerance(shape, TopAbs_VERTEX), kHeld, kHeld * kExact);
}

TEST(Rhino, HoldsAVertexToNoLooserThanTheSewingCeiling) {
    const RhinoImport read = imported(fixtures::loose_vertex());
    ASSERT_EQ(read.objects.size(), 1U);
    const TopoDS_Shape& shape = detail::ShapeAccess::occt(read.objects.front().shape);
    EXPECT_LE(BRep_Tool::MaxTolerance(shape, TopAbs_VERTEX), detail::kSewingCeiling);
}

// --- Files --------------------------------------------------------------------

TEST_F(RhinoFile, ReadsAFileNamingItsObjectsForIt) {
    const auto path = written("ring.3dm", fixtures::box());
    const auto read = import_3dm(path, Interrupt::never());
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->objects.size(), 1U);
    EXPECT_EQ(read->objects.front().name, "ring");
}

TEST_F(RhinoFile, RefusesWhatIsNotARhinoModel) {
    expect_refused(read({}), "empty");
    const std::string_view text = "This is not a Rhino model.";
    Bytes garbage;
    for (const char each : text) {
        garbage.push_back(static_cast<std::byte>(each));
    }
    expect_refused(read(garbage), "not a Rhino model");
    Bytes truncated = fixtures::box();
    truncated.resize(truncated.size() / 2);
    expect_refused(read(truncated), "not a Rhino model");

    const auto missing = std::filesystem::temp_directory_path() / "lilivy-no-such-file.3dm";
    expect_refused(import_3dm(missing, Interrupt::never()), "no such file",
                   "lilivy-no-such-file.3dm");
}

TEST_F(RhinoFile, RefusesAFileOverTheCapUnread) {
    // A valid file grown one byte past the cap (sparse: nothing is written
    // to the disk), refused before openNURBS opens it.
    const auto path = written("big.3dm", fixtures::box());
    std::filesystem::resize_file(path, kRhinoFileCap + 1);
    expect_refused(import_3dm(path, Interrupt::never()), "512 MiB", "big.3dm");
}

TEST(Rhino, StopsWhenAskedTo) {
    std::stop_source source;
    source.request_stop();
    const Interrupt stopped{source.get_token()};
    const auto read = detail::read_3dm(fixtures::box(), kName, stopped);
    ASSERT_FALSE(read.has_value());
    EXPECT_EQ(read.error().kind, GeometryErrorKind::Cancelled) << read.error().message.text();
}

}  // namespace
}  // namespace lilivy::geometry
