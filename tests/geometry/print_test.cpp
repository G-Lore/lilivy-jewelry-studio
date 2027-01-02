// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/print.hpp"

#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Shell.hxx>
#include <gp_Pnt.hxx>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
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
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/cutter.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/gem.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/ring.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "lilivy/geometry/transform.hpp"
#include "print_checks.hpp"
#include "shape_access.hpp"
#include "unfinished.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;
using core::Vector3;

constexpr double kPi = std::numbers::pi;
constexpr std::size_t kHeaderBytes = 80;
constexpr std::size_t kCountBytes = 4;
constexpr std::size_t kTriangleBytes = 50;
constexpr std::size_t kFloatBytes = 4;

Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.value_or(detail::ShapeAccess::wrap(BRepPrimAPI_MakeBox{1.0, 1.0, 1.0}.Shape()));
}

/// A cube of `side` from the origin, moved by `x` along x.
Shape cube(double side, double x = 0.0) {
    const Shape box = made(make_box(Millimetres{side}, Millimetres{side}, Millimetres{side}));
    return made(transform(box, core::Transform::translation({.x = x, .y = 0.0, .z = 0.0}).value()));
}

std::vector<char> bytes_of(const std::filesystem::path& path) {
    std::ifstream file{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

/// The little-endian 32-bit word at `at` in `bytes`.
std::uint32_t word_at(const std::vector<char>& bytes, std::size_t at) {
    std::uint32_t word = 0;
    for (std::size_t index = kFloatBytes; index > 0; --index) {
        constexpr unsigned kBitsPerByte = 8;
        word = (word << kBitsPerByte) | static_cast<unsigned char>(bytes.at(at + index - 1));
    }
    return word;
}

/// The triangles of the binary STL file `bytes`, as read: three corners
/// each, unwelded.
core::Mesh triangles_of(const std::vector<char>& bytes) {
    const std::uint32_t count = word_at(bytes, kHeaderBytes);
    core::Mesh corners;
    for (std::uint32_t triangle = 0; triangle < count; ++triangle) {
        const std::size_t start = kHeaderBytes + kCountBytes + (triangle * kTriangleBytes);
        for (std::size_t corner = 1; corner <= 3; ++corner) {
            const auto at = [&](std::size_t axis) {
                return static_cast<double>(std::bit_cast<float>(
                    word_at(bytes, start + (((corner * 3) + axis) * kFloatBytes))));
            };
            corners.positions.push_back({.x = at(0), .y = at(1), .z = at(2)});
        }
        corners.triangles.push_back({triangle * 3, (triangle * 3) + 1, (triangle * 3) + 2});
    }
    return corners;
}

/// The box holding every corner of the binary STL file `bytes`, as read.
core::Aabb corners_box(const std::vector<char>& bytes) {
    return core::bounds(triangles_of(bytes)).value_or(core::Aabb{});
}

/// That the binary STL file at `path` is closed and manifold, welded as
/// the export welds.
void expect_closed(const std::filesystem::path& path) {
    const core::Mesh welded = core::weld(triangles_of(bytes_of(path)), kModelingTolerance.value());
    ASSERT_FALSE(welded.triangles.empty());
    const core::MeshClosure closure = core::mesh_closure(welded);
    EXPECT_EQ(closure.boundary_edges, 0U);
    EXPECT_EQ(closure.non_manifold_edges, 0U);
}

/// Each test's own directory, removed after it.
class Print : public ::testing::Test {
protected:
    void SetUp() override {
        const auto* const test = ::testing::UnitTest::GetInstance()->current_test_info();
        std::random_device random;
        directory_ = std::filesystem::temp_directory_path() /
                     std::format("lilivy-print-{}-{}", test->name(), random());
        std::filesystem::create_directories(directory_);
    }

    void TearDown() override {
        std::error_code ignored;
        std::filesystem::remove_all(directory_, ignored);
    }

    [[nodiscard]] std::filesystem::path file(std::string_view name) const {
        return directory_ / name;
    }

private:
    std::filesystem::path directory_;
};

/// That `report` was refused as `kind`, with `words` in its message, and
/// that nothing was written at `path`.
void expect_refused(const std::expected<PrintReport, GeometryError>& report, GeometryErrorKind kind,
                    std::string_view words, const std::filesystem::path& path) {
    ASSERT_FALSE(report.has_value());
    EXPECT_EQ(report.error().kind, kind) << report.error().message.text();
    EXPECT_NE(report.error().message.text().find(words), std::string::npos)
        << report.error().message.text();
    EXPECT_FALSE(std::filesystem::exists(path));
    EXPECT_EQ(unfinished_in(path.parent_path()), 0U);
}

// A shank, the ring a casting house is sent, exports closed in one shell,
// its volume the Pappus volume less what the chords cut off; the binary
// file is the size its count makes it and its header says units and
// scale.
TEST_F(Print, ShankExportsClosed) {
    const core::RingSize size = core::RingSize::from_us(core::UsRingSize::from_number(7.0).value());
    constexpr double kWidth = 3.0;
    constexpr double kThickness = 1.8;
    const core::ProfileOutline flat =
        core::profile_outline(core::ProfileKind::Flat, Millimetres{kWidth}, Millimetres{kThickness})
            .value();
    const std::array shapes{made(make_shank(size, flat, flat))};
    const auto path = file("shank.stl");
    const auto report = export_print_stl(path, shapes, PrintOptions{});
    ASSERT_TRUE(report.has_value()) << report.error().message.text();
    EXPECT_EQ(report->solids, 1U);
    EXPECT_DOUBLE_EQ(report->scale, 1.0);
    const double radius = size.diameter().value() / 2.0;
    const double pappus = 2.0 * kPi * (radius + (kThickness / 2.0)) * kWidth * kThickness;
    // Chords within 5 µm of a circle of 8 to 10 mm lose well under 0.1 %.
    EXPECT_LT(report->volume, pappus);
    EXPECT_NEAR(report->volume, pappus, pappus * 1e-3);
    EXPECT_NEAR(report->bounds.max.z, radius + kThickness, 1e-6);
    EXPECT_NEAR(report->bounds.max.y - report->bounds.min.y, kWidth, 1e-6);

    const std::vector<char> bytes = bytes_of(path);
    ASSERT_GT(bytes.size(), kHeaderBytes + kCountBytes);
    EXPECT_EQ(word_at(bytes, kHeaderBytes), report->triangles);
    EXPECT_EQ(bytes.size(), kHeaderBytes + kCountBytes + (report->triangles * kTriangleBytes));
    const std::string header{bytes.begin(), bytes.begin() + kHeaderBytes};
    EXPECT_TRUE(header.starts_with("Lilivy print STL units=mm scale=1.000000")) << header;
}

// Every kind of solid the project makes meshes closed and manifold once
// welded: curved faces, poles, apexes, seams, swept splines, facets and
// booleans. Were one not, the mesher would be wrong, not the check.
TEST_F(Print, EverySolidKindMeshesClosed) {
    const core::RingSize size = core::RingSize::from_us(core::UsRingSize::from_number(6.0).value());
    const auto outline = [](core::ProfileKind kind, double width, double thickness) {
        return core::profile_outline(kind, Millimetres{width}, Millimetres{thickness}).value();
    };
    const core::Gem round = core::Gem::make(core::Cut::RoundBrilliant,
                                            core::GemSize::diameter(Millimetres{1.5}).value(),
                                            core::GemMaterial::Diamond, core::Frame::world())
                                .value();
    const std::vector<Shape> shapes{
        made(make_sphere({.x = 0, .y = 0, .z = 0}, Millimetres{2.0})),
        made(make_cylinder({.x = 10, .y = 0, .z = 0}, {.x = 0, .y = 0, .z = 1}, Millimetres{1.0},
                           Millimetres{3.0})),
        made(make_cone({.x = 20, .y = 0, .z = 0}, {.x = 0, .y = 0, .z = 1}, Millimetres{1.5},
                       Millimetres{0.0}, Millimetres{2.0})),
        made(make_torus({.x = 40, .y = 0, .z = 0}, {.x = 0, .y = 0, .z = 1}, Millimetres{5.0},
                        Millimetres{1.0})),
        made(transform(made(make_shank(size, outline(core::ProfileKind::ComfortFit, 2.5, 1.6),
                                       outline(core::ProfileKind::ComfortFit, 5.0, 2.2))),
                       core::Transform::translation({.x = 0, .y = 40, .z = 0}).value())),
        made(transform(made(make_gem(round)),
                       core::Transform::translation({.x = 60, .y = 0, .z = 0}).value())),
        made(transform(made(make_cutter(round, core::CutterSpec::standard())),
                       core::Transform::translation({.x = 70, .y = 0, .z = 0}).value())),
    };
    for (std::size_t index = 0; index < shapes.size(); ++index) {
        const auto report = export_print_stl(file(std::format("{}.stl", index)),
                                             std::span{&shapes[index], 1}, PrintOptions{});
        EXPECT_TRUE(report.has_value()) << index << ": " << report.error().message.text();
    }
}

// A solid turned inside out meshes wound inward; it is written wound
// outward, enclosing its volume, and each triangle's normal points away
// from the cube's centre.
TEST_F(Print, InsideOutSolidIsWrittenOutward) {
    const Shape reversed =
        detail::ShapeAccess::wrap(detail::ShapeAccess::occt(cube(10.0)).Reversed());
    const std::array shapes{reversed};
    const auto path = file("reversed.stl");
    const auto report = export_print_stl(path, shapes, PrintOptions{});
    ASSERT_TRUE(report.has_value()) << report.error().message.text();
    EXPECT_NEAR(report->volume, 1000.0, 1e-9);

    const std::vector<char> bytes = bytes_of(path);
    for (std::size_t triangle = 0; triangle < report->triangles; ++triangle) {
        const std::size_t start = kHeaderBytes + kCountBytes + (triangle * kTriangleBytes);
        const auto at = [&](std::size_t word) {
            return static_cast<double>(
                std::bit_cast<float>(word_at(bytes, start + (word * kFloatBytes))));
        };
        // The normal, then the first corner: from the centre (5, 5, 5) out
        // to the corner's face, along the normal.
        const double outward =
            (at(0) * (at(3) - 5.0)) + (at(1) * (at(4) - 5.0)) + (at(2) * (at(5) - 5.0));
        EXPECT_GT(outward, 0.0) << triangle;
    }
}

// A sheet a boolean left on a solid's outside is drawn, and bounds no metal:
// the file holds the solid alone, closed.
TEST_F(Print, ASheetOnASolidIsLeftOut) {
    const Shape box = cube(10.0);
    BRepBuilderAPI_MakePolygon outline{gp_Pnt{-3.0, 0.0, 0.0}, gp_Pnt{-3.0, 4.0, 0.0},
                                       gp_Pnt{-3.0, 4.0, 4.0}, gp_Pnt{-3.0, 0.0, 4.0}, true};
    const BRep_Builder builder;
    TopoDS_Shell sheet;
    builder.MakeShell(sheet);
    builder.Add(sheet, BRepBuilderAPI_MakeFace{outline.Wire(), true}.Face());
    TopoDS_Shape solid = TopExp_Explorer{detail::ShapeAccess::occt(box), TopAbs_SOLID}.Current();
    builder.Add(solid, sheet.Oriented(TopAbs_EXTERNAL));
    const std::array shapes{detail::ShapeAccess::wrap(solid)};
    const auto report = export_print_stl(file("sheet.stl"), shapes, PrintOptions{});
    ASSERT_TRUE(report.has_value()) << report.error().message.text();
    EXPECT_EQ(report->solids, 1U);
    EXPECT_NEAR(report->volume, 1000.0, 1e-6);
    EXPECT_NEAR(report->bounds.min.x, 0.0, 1e-9);
}

// The overlap check sees an inside-out solid as the part it bounds, not as
// all the space outside it: touching another, it is written; holding
// another inside it, it is refused.
TEST_F(Print, InsideOutSolidIsCheckedForOverlapAsThePart) {
    const Shape reversed =
        detail::ShapeAccess::wrap(detail::ShapeAccess::occt(cube(10.0)).Reversed());
    const auto path = file("reversed.stl");
    const std::array touching{reversed, cube(10.0, 10.0)};
    const auto report = export_print_stl(path, touching, PrintOptions{});
    ASSERT_TRUE(report.has_value()) << report.error().message.text();
    EXPECT_NEAR(report->volume, 2000.0, 1e-9);

    std::filesystem::remove(path);
    const std::array nested{reversed, cube(2.0, 4.0)};
    expect_refused(export_print_stl(path, nested, PrintOptions{}),
                   GeometryErrorKind::InvalidArgument, "inputs 1 and 2 overlap", path);
}

// What is not solids is refused, naming it: an open shell cannot be
// printed.
TEST_F(Print, OpenShellIsRefused) {
    const Shape shell = detail::ShapeAccess::wrap(BRepPrimAPI_MakeBox{1.0, 1.0, 1.0}.Shell());
    const std::array shapes{cube(1.0, 5.0), shell};
    const auto path = file("open.stl");
    expect_refused(export_print_stl(path, shapes, PrintOptions{}),
                   GeometryErrorKind::InvalidArgument, "input 2 is not a solid", path);
}

// Two cubes that overlap are refused; apart, or only touching face to
// face, they are written as two shells. Solids that overlap within one
// input are refused too.
TEST_F(Print, OverlappingSolidsAreRefused) {
    const auto path = file("cubes.stl");
    const std::array overlapping{cube(10.0), cube(10.0, 5.0)};
    expect_refused(export_print_stl(path, overlapping, PrintOptions{}),
                   GeometryErrorKind::InvalidArgument,
                   "inputs 1 and 2 overlap: union them, or leave one out", path);

    TopoDS_Compound both;
    const BRep_Builder builder;
    builder.MakeCompound(both);
    builder.Add(both, detail::ShapeAccess::occt(overlapping[0]));
    builder.Add(both, detail::ShapeAccess::occt(overlapping[1]));
    const std::array one{cube(1.0, 50.0), detail::ShapeAccess::wrap(both)};
    expect_refused(export_print_stl(path, one, PrintOptions{}), GeometryErrorKind::InvalidArgument,
                   "input 2 holds solids that overlap", path);

    for (const double x : {20.0, 10.0}) {
        const std::array apart{cube(10.0), cube(10.0, x)};
        const auto report = export_print_stl(path, apart, PrintOptions{});
        ASSERT_TRUE(report.has_value()) << x << ": " << report.error().message.text();
        EXPECT_EQ(report->solids, 2U);
        EXPECT_EQ(report->triangles, 24U);
        EXPECT_NEAR(report->volume, 2000.0, 1e-9);
    }
}

/// `PrintOptions` that unite overlapping solids.
PrintOptions uniting() {
    PrintOptions options;
    options.unite_overlaps = true;
    return options;
}

// Asked to, the export unites overlapping solids instead of refusing them:
// two cubes that overlap by half become one closed mesh of their union's
// volume, reporting its progress to the whole. A cube that only touches
// them stays a solid of its own, and so does one apart; solids joined by a
// chain of overlaps are one union, and solids that overlap within one
// input are united too.
TEST_F(Print, OverlappingSolidsAreUnitedWhenAsked) {
    const auto path = file("cubes.stl");
    const std::array overlapping{cube(10.0), cube(10.0, 5.0)};
    expect_refused(export_print_stl(path, overlapping, PrintOptions{}),
                   GeometryErrorKind::InvalidArgument, "inputs 1 and 2 overlap", path);
    const std::stop_source source;
    const Interrupt interrupt{source.get_token()};
    const auto united = export_print_stl(path, overlapping, uniting(), interrupt);
    ASSERT_TRUE(united.has_value()) << united.error().message.text();
    EXPECT_EQ(united->solids, 1U);
    EXPECT_EQ(united->united, 2U);
    EXPECT_NEAR(united->volume, 1500.0, 1e-9);
    EXPECT_NEAR(united->bounds.max.x - united->bounds.min.x, 15.0, 1e-6);
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 1.0);
    expect_closed(path);

    const std::array four{cube(10.0), cube(10.0, 5.0), cube(10.0, 15.0), cube(10.0, 40.0)};
    const auto beside = export_print_stl(path, four, uniting());
    ASSERT_TRUE(beside.has_value()) << beside.error().message.text();
    EXPECT_EQ(beside->solids, 3U);
    EXPECT_EQ(beside->united, 2U);
    EXPECT_NEAR(beside->volume, 3500.0, 1e-9);
    // Which went into the union, what each put in, and what stands apart.
    ASSERT_EQ(beside->unions.size(), 1U);
    EXPECT_EQ(beside->unions.front().inputs, (std::vector<std::size_t>{0, 1}));
    ASSERT_EQ(beside->unions.front().parts.size(), 2U);
    EXPECT_NEAR(beside->unions.front().parts[0], 1000.0, 1e-9);
    EXPECT_NEAR(beside->unions.front().volume, 1500.0, 1e-9);
    ASSERT_EQ(beside->apart.size(), four.size());
    EXPECT_EQ(beside->apart[0], 0.0);
    EXPECT_EQ(beside->apart[1], 0.0);
    EXPECT_NEAR(beside->apart[2], 1000.0, 1e-9);
    EXPECT_NEAR(beside->apart[3], 1000.0, 1e-9);

    // The first two stand apart, and the third overlaps both: one chain.
    const std::array chain{cube(10.0), cube(10.0, 14.0), cube(10.0, 8.0)};
    const auto chained = export_print_stl(path, chain, uniting());
    ASSERT_TRUE(chained.has_value()) << chained.error().message.text();
    EXPECT_EQ(chained->solids, 1U);
    EXPECT_EQ(chained->united, 3U);
    EXPECT_NEAR(chained->volume, 2400.0, 1e-9);
    expect_closed(path);

    TopoDS_Compound both;
    const BRep_Builder builder;
    builder.MakeCompound(both);
    builder.Add(both, detail::ShapeAccess::occt(overlapping[0]));
    builder.Add(both, detail::ShapeAccess::occt(overlapping[1]));
    const std::array one{detail::ShapeAccess::wrap(both)};
    const auto inside = export_print_stl(path, one, uniting());
    ASSERT_TRUE(inside.has_value()) << inside.error().message.text();
    EXPECT_EQ(inside->solids, 1U);
    EXPECT_EQ(inside->united, 2U);
    EXPECT_NEAR(inside->volume, 1500.0, 1e-9);
    ASSERT_EQ(inside->unions.size(), 1U);
    EXPECT_EQ(inside->unions.front().inputs, std::vector<std::size_t>{0});
    EXPECT_NEAR(inside->unions.front().parts.at(0), 2000.0, 1e-9);

    // A shape one of whose solids overlaps another shape's: the other solid is
    // apart. The shrinkage allowance makes the file larger, not these.
    TopoDS_Compound pair;
    builder.MakeCompound(pair);
    builder.Add(pair, detail::ShapeAccess::occt(four[0]));
    builder.Add(pair, detail::ShapeAccess::occt(four[3]));
    const std::array in_part{detail::ShapeAccess::wrap(pair), four[1]};
    PrintOptions shrinking = uniting();
    shrinking.shrinkage = 0.02;
    const auto partly = export_print_stl(path, in_part, shrinking);
    ASSERT_TRUE(partly.has_value()) << partly.error().message.text();
    ASSERT_EQ(partly->unions.size(), 1U);
    EXPECT_EQ(partly->unions.front().inputs, (std::vector<std::size_t>{0, 1}));
    EXPECT_NEAR(partly->unions.front().volume, 1500.0, 1e-9);
    EXPECT_NEAR(partly->apart.at(0), 1000.0, 1e-9);
    EXPECT_EQ(partly->apart.at(1), 0.0);

    const std::array apart{cube(10.0), cube(10.0, 10.0)};
    const auto none = export_print_stl(path, apart, uniting());
    ASSERT_TRUE(none.has_value()) << none.error().message.text();
    EXPECT_EQ(none->solids, 2U);
    EXPECT_EQ(none->united, 0U);
    EXPECT_TRUE(none->unions.empty());
}

// A union counts the solids it holds, not its shells: two balls 1.998 mm
// apart overlap by less than the print deflection, so they are united but
// their meshes stay apart, two solids in one mesh; a hollow ball united
// with a cube is one solid, its cavity none.
TEST_F(Print, AUnionCountsTheSolidsItHolds) {
    const auto path = file("pieces.stl");
    const std::array balls{made(make_sphere({.x = 0, .y = 0, .z = 0}, Millimetres{1.0})),
                           made(make_sphere({.x = 1.998, .y = 0, .z = 0}, Millimetres{1.0}))};
    const auto apart = export_print_stl(path, balls, uniting());
    ASSERT_TRUE(apart.has_value()) << apart.error().message.text();
    EXPECT_EQ(apart->united, 2U);
    EXPECT_EQ(apart->solids, 2U);

    const Shape inner = made(make_sphere({.x = 0, .y = 0, .z = 0}, Millimetres{3.0}));
    const std::array hollow{
        made(boolean_difference(made(make_sphere({.x = 0, .y = 0, .z = 0}, Millimetres{5.0})),
                                std::span{&inner, 1})),
        cube(4.0, 4.0)};
    const auto one = export_print_stl(path, hollow, uniting());
    ASSERT_TRUE(one.has_value()) << one.error().message.text();
    EXPECT_EQ(one->united, 2U);
    EXPECT_EQ(one->solids, 1U);
    expect_closed(path);
}

// Curved solids unite closed too: a cylinder through a torus's tube is one
// mesh, whose volume is the kernel's union's less what meshing at the
// print deflection loses: chords within 5 µm of a circle of 0.8 mm cut off
// under (4/3)(0.005/0.8), about 0.8 %, of its area.
TEST_F(Print, CylinderThroughATorusUnitesClosed) {
    const std::array parts{made(make_torus({.x = 0, .y = 0, .z = 0}, {.x = 0, .y = 0, .z = 1},
                                           Millimetres{5.0}, Millimetres{1.0})),
                           made(make_cylinder({.x = 5, .y = 0, .z = -3}, {.x = 0, .y = 0, .z = 1},
                                              Millimetres{0.8}, Millimetres{6.0}))};
    const auto path = file("torus.stl");
    const auto united = export_print_stl(path, parts, uniting());
    ASSERT_TRUE(united.has_value()) << united.error().message.text();
    EXPECT_EQ(united->solids, 1U);
    EXPECT_EQ(united->united, 2U);
    expect_closed(path);
    const double kernel = volume(made(boolean_union(parts))).value_or(0.0);
    EXPECT_LT(united->volume, kernel);
    EXPECT_GT(united->volume, kernel * (1.0 - 1e-2));
}

// The cheap test before the boolean (#116): two balls whose boxes meet but
// that stand 1.3 mm apart are told apart by their distance, and no boolean
// measures them; two cubes face to face come within the tolerance, and the
// boolean finds they only touch.
TEST_F(Print, SolidsApartNeedNoBoolean) {
    const auto path = file("apart.stl");
    const std::array balls{made(make_sphere({.x = 0.0, .y = 0.0, .z = 0.0}, Millimetres{5.0})),
                           made(make_sphere({.x = 8.0, .y = 8.0, .z = 0.0}, Millimetres{5.0}))};
    const auto apart = export_print_stl(path, balls, PrintOptions{});
    ASSERT_TRUE(apart.has_value()) << apart.error().message.text();
    EXPECT_EQ(apart->solids, 2U);
    EXPECT_EQ(apart->overlap_booleans, 0U);

    const std::array touching{cube(10.0), cube(10.0, 10.0)};
    const auto faces = export_print_stl(path, touching, PrintOptions{});
    ASSERT_TRUE(faces.has_value()) << faces.error().message.text();
    EXPECT_EQ(faces->overlap_booleans, 1U);
}

// A ball wholly inside another has its whole surface well clear of the
// other's: the distance test sees that one lies inside the other, and
// the boolean refuses them.
TEST_F(Print, ASolidInsideAnotherIsStillRefused) {
    const auto path = file("nested.stl");
    const std::array nested{made(make_sphere({.x = 0.0, .y = 0.0, .z = 0.0}, Millimetres{5.0})),
                            made(make_sphere({.x = 0.5, .y = 0.0, .z = 0.0}, Millimetres{1.0}))};
    expect_refused(export_print_stl(path, nested, PrintOptions{}),
                   GeometryErrorKind::InvalidArgument, "inputs 1 and 2 overlap", path);
}

// A shrinkage of 2 % makes the file 1/0.98 of the design about the centre
// of its box: what is read back from the file, as the header says.
TEST_F(Print, ShrinkageScalesAboutTheCentre) {
    const std::array shapes{cube(10.0)};
    const auto path = file("cube.stl");
    PrintOptions options;
    options.shrinkage = 0.02;
    const auto report = export_print_stl(path, shapes, options);
    ASSERT_TRUE(report.has_value()) << report.error().message.text();
    constexpr double kScale = 1.0 / 0.98;
    EXPECT_DOUBLE_EQ(report->scale, kScale);
    EXPECT_NEAR(report->volume, 1000.0 * kScale * kScale * kScale, 1e-9);

    const std::vector<char> bytes = bytes_of(path);
    const core::Aabb read = corners_box(bytes);
    constexpr double kFloat = 1e-5;  // Single precision, at 10 mm.
    for (const double low : {read.min.x, read.min.y, read.min.z}) {
        EXPECT_NEAR(low, 5.0 - (5.0 * kScale), kFloat);
    }
    for (const double high : {read.max.x, read.max.y, read.max.z}) {
        EXPECT_NEAR(high, 5.0 + (5.0 * kScale), kFloat);
    }
    EXPECT_NEAR(report->bounds.max.x - report->bounds.min.x, 10.0 * kScale, 1e-12);
    const std::string header{bytes.begin(), bytes.begin() + kHeaderBytes};
    EXPECT_TRUE(header.starts_with("Lilivy print STL units=mm scale=1.020408")) << header;
}

// An ASCII file says the same on its `solid` line, and reads back as the
// solid written.
TEST_F(Print, AsciiReadsBackAsTheSolid) {
    const std::array shapes{cube(10.0, 3.0)};
    const auto path = file("cube.stl");
    PrintOptions options;
    options.binary = false;
    const auto report = export_print_stl(path, shapes, options);
    ASSERT_TRUE(report.has_value()) << report.error().message.text();
    const std::vector<char> bytes = bytes_of(path);
    const std::string text{bytes.begin(), bytes.end()};
    EXPECT_TRUE(text.starts_with("solid Lilivy print STL units=mm scale=1.000000\n")) << text;
    const auto read = import_stl(path);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_TRUE(is_solids(*read));
    EXPECT_NEAR(volume(*read).value_or(0.0), 1000.0, 1e-3);
}

// The shapes printed keep their own triangulation: the print mesh is made
// on a copy, so the document's shapes are not meshed at 5 µm behind its
// back.
TEST_F(Print, ShapesAreLeftUnmeshed) {
    const std::array shapes{made(make_sphere({.x = 0, .y = 0, .z = 0}, Millimetres{2.0}))};
    ASSERT_TRUE(export_print_stl(file("sphere.stl"), shapes, PrintOptions{}).has_value());
    for (TopExp_Explorer faces{detail::ShapeAccess::occt(shapes[0]), TopAbs_FACE}; faces.More();
         faces.Next()) {
        TopLoc_Location location;
        EXPECT_TRUE(BRep_Tool::Triangulation(TopoDS::Face(faces.Current()), location).IsNull());
    }
}

// Options out of range, and nothing to print, are refused before anything
// is meshed; a file already there is left whole.
TEST_F(Print, BadOptionsAreRefused) {
    const std::array shapes{cube(1.0)};
    const auto path = file("cube.stl");
    PrintOptions fine_deflection;
    fine_deflection.deflection = Millimetres{0.0005};
    expect_refused(export_print_stl(path, shapes, fine_deflection),
                   GeometryErrorKind::InvalidArgument, "deflection", path);
    for (const double angle : {0.0, 0.99, 91.0}) {
        PrintOptions options;
        options.angular_deflection = core::Degrees{angle};
        expect_refused(export_print_stl(path, shapes, options), GeometryErrorKind::InvalidArgument,
                       "angular deflection", path);
    }
    for (const double shrinkage : {-0.01, 0.25}) {
        PrintOptions options;
        options.shrinkage = shrinkage;
        expect_refused(export_print_stl(path, shapes, options), GeometryErrorKind::InvalidArgument,
                       "shrinkage", path);
    }
    expect_refused(export_print_stl(path, std::span<const Shape>{}, PrintOptions{}),
                   GeometryErrorKind::InvalidArgument, "nothing to print", path);

    {
        std::ofstream there{path, std::ios::binary};
        there << "kept";
    }
    const std::array overlapping{cube(10.0), cube(10.0, 5.0)};
    ASSERT_FALSE(export_print_stl(path, overlapping, PrintOptions{}).has_value());
    const std::vector<char> kept = bytes_of(path);
    EXPECT_EQ(std::string(kept.begin(), kept.end()), "kept");
}

// An export stopped before it starts is cancelled and writes nothing,
// with solids apart and with solids whose boxes meet: either way the stop
// is seen before the first solid is copied. A stop in mid-export is
// `StopAtEachCheckWritesNothing`'s.
TEST_F(Print, StoppedExportWritesNothing) {
    std::stop_source source;
    source.request_stop();
    const Interrupt interrupt{source.get_token()};
    const std::array apart{cube(10.0), cube(10.0, 20.0)};
    const std::filesystem::path first = file("apart.stl");
    expect_refused(export_print_stl(first, apart, PrintOptions{}, interrupt),
                   GeometryErrorKind::Cancelled, "cancelled", first);
    const std::array touching{cube(10.0), cube(10.0, 10.0)};
    const std::filesystem::path second = file("touching.stl");
    expect_refused(export_print_stl(second, touching, PrintOptions{}, interrupt),
                   GeometryErrorKind::Cancelled, "cancelled", second);
}

using detail::PrintCheck;

/// The places `export_print_stl` of `shapes` with `options` looks for a
/// stop, in order, when none comes; or none if it fails.
std::vector<PrintCheck> checks_of(const std::filesystem::path& path, std::span<const Shape> shapes,
                                  const PrintOptions& options) {
    std::vector<PrintCheck> checks;
    const auto report =
        detail::export_print_stl(path, shapes, options, Interrupt::never(),
                                 [&checks](PrintCheck check) { checks.push_back(check); });
    EXPECT_TRUE(report.has_value()) << report.error().message.text();
    return report ? checks : std::vector<PrintCheck>{};
}

/// That a stop requested at each of the `count` places the export of
/// `shapes` with `options` looks for one is seen there: the export is
/// cancelled, writes nothing, leaves no staging file, and looks nowhere
/// after (#122).
void expect_stopped_at_each(const std::filesystem::path& path, std::span<const Shape> shapes,
                            const PrintOptions& options, std::size_t count) {
    for (std::size_t at = 0; at < count; ++at) {
        SCOPED_TRACE(at);
        std::stop_source source;
        const Interrupt interrupt{source.get_token()};
        std::size_t seen = 0;
        const auto stopped = detail::export_print_stl(path, shapes, options, interrupt,
                                                      [&seen, &source, at](PrintCheck) {
                                                          if (seen++ == at) {
                                                              source.request_stop();
                                                          }
                                                      });
        expect_refused(stopped, GeometryErrorKind::Cancelled, "cancelled", path);
        EXPECT_EQ(seen, at + 1);
    }
}

// A stop requested in mid-export, at any of the places it looks for one,
// cancels it there and writes nothing (#122): two cubes face to face are
// two solids copied, one pair whose distance and common volume are
// measured, two solids meshed and the write.
TEST_F(Print, StopAtEachCheckWritesNothing) {
    const std::array touching{cube(10.0), cube(10.0, 10.0)};
    const auto path = file("touching.stl");
    const std::vector<PrintCheck> checks = checks_of(path, touching, PrintOptions{});
    using enum PrintCheck;
    ASSERT_EQ(checks, (std::vector{Copy, Copy, Pair, Distance, Boolean, Mesh, Mesh, Write}));
    std::filesystem::remove(path);
    expect_stopped_at_each(path, touching, PrintOptions{}, checks.size());
}

// A stop requested in mid-union writes nothing, nor one at any other
// place an export that unites looks for it: two cubes that overlap, and a
// third that touches the second, are three solids copied, two pairs
// measured, three solids meshed, one union and the write.
TEST_F(Print, StopInMidUnionWritesNothing) {
    const std::array three{cube(10.0), cube(10.0, 5.0), cube(10.0, 15.0)};
    const auto path = file("united.stl");
    const std::vector<PrintCheck> checks = checks_of(path, three, uniting());
    using enum PrintCheck;
    ASSERT_EQ(checks, (std::vector{Copy, Copy, Copy, Pair, Distance, Boolean, Pair, Distance,
                                   Boolean, Mesh, Mesh, Mesh, Unite, Write}));
    std::filesystem::remove(path);
    expect_stopped_at_each(path, three, uniting(), checks.size());
}

// An export not stopped reports its progress through to the whole: two
// touching cubes are one pair checked and two solids meshed, three stages.
TEST_F(Print, ExportReportsProgressToTheWhole) {
    const std::stop_source source;
    const Interrupt interrupt{source.get_token()};
    const std::array touching{cube(10.0), cube(10.0, 10.0)};
    const auto report = export_print_stl(file("touching.stl"), touching, PrintOptions{}, interrupt);
    ASSERT_TRUE(report.has_value()) << report.error().message.text();
    EXPECT_DOUBLE_EQ(interrupt.fraction(), 1.0);
}

}  // namespace
}  // namespace lilivy::geometry
