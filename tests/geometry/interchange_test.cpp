// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/interchange.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <Quantity_Color.hxx>
#include <Quantity_TypeOfColor.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <STEPControl_StepModelType.hxx>
#include <TCollection_ExtendedString.hxx>
#include <TDF_Label.hxx>
#include <TDocStd_Document.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS_Shape.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_ColorType.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_LayerTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <gtest/gtest.h>

#include <array>
#include <cfenv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <iterator>
#include <limits>
#include <numbers>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "colour_channel.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tessellate.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "make_handle.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;
using core::Rgb;
using core::Vector3;

constexpr double kPi = std::numbers::pi;
// Volumes agree with their formulas to this, relative to the volume.
constexpr double kRelative = 1e-6;
constexpr Millimetres kDeflection{0.05};
constexpr Rgb kGold{.red = 212, .green = 175, .blue = 55};
constexpr Rgb kRuby{.red = 155, .green = 17, .blue = 30};

constexpr std::size_t kHeaderBytes = 80;
constexpr std::size_t kCountBytes = 4;
constexpr std::size_t kTriangleBytes = 50;

Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.value_or(detail::ShapeAccess::wrap(BRepPrimAPI_MakeBox{1.0, 1.0, 1.0}.Shape()));
}

Shape cube() { return made(make_box(Millimetres{10.0}, Millimetres{10.0}, Millimetres{10.0})); }

void expect_volume(const Shape& shape, double expected) {
    const auto enclosed = volume(shape);
    ASSERT_TRUE(enclosed.has_value()) << enclosed.error().message.text();
    EXPECT_NEAR(*enclosed, expected, expected * kRelative);
}

/// That `result` failed as `kind`, with a message that names `file`.
template <typename T>
void expect_refused(const std::expected<T, GeometryError>& result, GeometryErrorKind kind,
                    const std::filesystem::path& file) {
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind, kind) << result.error().message.text();
    EXPECT_NE(result.error().message.text().find(file.filename().string()), std::string::npos)
        << result.error().message.text();
}

std::vector<char> bytes_of(const std::filesystem::path& path) {
    std::ifstream file{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

void write_text(const std::filesystem::path& path, std::string_view text) {
    std::ofstream file{path, std::ios::binary};
    file << text;
}

/// A binary STL file's triangle count: little-endian, after the header.
std::uint32_t binary_count(const std::vector<char>& bytes) {
    std::uint32_t count = 0;
    for (std::size_t index = kCountBytes; index > 0; --index) {
        constexpr unsigned kBitsPerByte = 8;
        count = (count << kBitsPerByte) |
                static_cast<unsigned char>(bytes.at(kHeaderBytes + index - 1));
    }
    return count;
}

/// Each test's own directory, removed after it.
class Interchange : public ::testing::Test {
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

    [[nodiscard]] std::filesystem::path file(std::string_view name) const {
        return directory_ / name;
    }

private:
    std::filesystem::path directory_;
};

TEST_F(Interchange, StepRoundTripKeepsShapesNamesLayersAndColours) {
    const Shape torus = made(make_torus(Point3{.x = 40.0, .y = 0.0, .z = 0.0},
                                        Vector3{.x = 0.0, .y = 0.0, .z = 1.0}, Millimetres{10.0},
                                        Millimetres{3.0}));
    const std::array<ExportObject, 2> written{
        ExportObject{.name = "Shank", .layer = "Metal", .colour = kGold, .shape = cube()},
        ExportObject{.name = "Stone", .layer = "Stones", .colour = kRuby, .shape = torus}};
    const auto path = file("ring.step");
    const auto exported = export_step(path, written);
    ASSERT_TRUE(exported.has_value()) << exported.error().message.text();

    const auto read = import_step(path);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->size(), 2U);
    const ImportedObject& shank = read->at(0);
    const ImportedObject& stone = read->at(1);
    EXPECT_EQ(shank.name, "Shank");
    EXPECT_EQ(shank.layer, "Metal");
    EXPECT_EQ(shank.colour, kGold);
    expect_volume(shank.shape, 1000.0);
    EXPECT_TRUE(is_solids(shank.shape));
    EXPECT_EQ(stone.name, "Stone");
    EXPECT_EQ(stone.layer, "Stones");
    EXPECT_EQ(stone.colour, kRuby);
    expect_volume(stone.shape, 2.0 * kPi * kPi * 10.0 * 3.0 * 3.0);
}

TEST_F(Interchange, StepKeepsObjectsThatShareAShapeOrArePlaced) {
    // Two objects of one shape, and a third that is that shape placed
    // elsewhere, as an import of an assembly's parts gives them.
    const Shape shared = cube();
    gp_Trsf along_x;
    along_x.SetTranslation(gp_Vec{20.0, 0.0, 0.0});
    const Shape placed = detail::ShapeAccess::wrap(
        detail::ShapeAccess::occt(shared).Moved(TopLoc_Location{along_x}));
    const std::array<ExportObject, 3> written{
        ExportObject{.name = "First", .layer = "Metal", .colour = kGold, .shape = shared},
        ExportObject{.name = "Second", .layer = "Stones", .colour = kRuby, .shape = shared},
        ExportObject{.name = "Placed", .layer = "Metal", .colour = kGold, .shape = placed}};
    const auto path = file("shared.step");
    ASSERT_TRUE(export_step(path, written).has_value());

    const auto read = import_step(path);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->size(), 3U);
    for (std::size_t index = 0; index < written.size(); ++index) {
        EXPECT_EQ(read->at(index).name, written.at(index).name);
        EXPECT_EQ(read->at(index).layer, written.at(index).layer);
        EXPECT_EQ(read->at(index).colour, written.at(index).colour);
        expect_volume(read->at(index).shape, 1000.0);
    }
    const auto mesh = tessellate(read->at(2).shape, kDeflection);
    ASSERT_TRUE(mesh.has_value());
    const auto box = core::bounds(*mesh);
    ASSERT_TRUE(box.has_value());
    EXPECT_NEAR(box->min.x, 20.0, kModelingTolerance.value());
    EXPECT_NEAR(box->max.x, 30.0, kModelingTolerance.value());
}

TEST_F(Interchange, StepImportFindsAStyleAndALayerOnASubShape) {
    // A file written as other systems write it: the part is a solid, and its
    // colour and layer are set on one of its faces.
    const auto path = file("subshape.step");
    {
        const auto document = detail::make_handle<TDocStd_Document>("MDTV-XCAF");
        XCAFDoc_DocumentTool::Set(document->Main(), false);
        const auto shapes = XCAFDoc_DocumentTool::ShapeTool(document->Main());
        const Shape held = cube();
        const TopoDS_Shape& solid = detail::ShapeAccess::occt(held);
        const TopExp_Explorer faces{solid, TopAbs_FACE};
        ASSERT_TRUE(faces.More());
        const TDF_Label part = shapes->AddShape(solid, false);
        const TDF_Label inside = shapes->AddSubShape(part, faces.Current());
        ASSERT_FALSE(inside.IsNull());
        XCAFDoc_DocumentTool::ColorTool(document->Main())
            ->SetColor(inside, Quantity_Color{0.2, 0.4, 0.6, Quantity_TOC_sRGB}, XCAFDoc_ColorSurf);
        XCAFDoc_DocumentTool::LayerTool(document->Main())
            ->SetLayer(inside, TCollection_ExtendedString{"Stones"});
        STEPCAFControl_Writer writer;
        ASSERT_TRUE(writer.Transfer(document));
        ASSERT_EQ(writer.Write(path.string().c_str()), IFSelect_RetDone);
        // The layer's nodes hold each other: unlinked, or they leak.
        document->Main().Root().ForgetAllAttributes(true);
    }
    const auto read = import_step(path);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->size(), 1U);
    EXPECT_EQ(read->front().layer, "Stones");
    EXPECT_EQ(read->front().colour, (Rgb{.red = 51, .green = 102, .blue = 153}));
}

// A factory caps what it takes, not how far what it makes reaches: a ball
// centred on the extent's edge reaches past it, and must survive its own
// export, as STEP and as STL.
TEST_F(Interchange, ADesignReachingPastTheExtentSurvivesItsExport) {
    const auto ball =
        make_sphere(Point3{.x = kModelingExtent.value(), .y = 0.0, .z = 0.0}, Millimetres{10.0});
    ASSERT_TRUE(ball.has_value()) << ball.error().message.text();
    const std::array<ExportObject, 1> written{
        ExportObject{.name = "Ball", .layer = "Metal", .colour = kGold, .shape = *ball}};
    const auto step = file("edge.step");
    ASSERT_TRUE(export_step(step, written).has_value());
    const auto read = import_step(step);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->size(), 1U);

    const auto stl = file("edge.stl");
    const std::array shapes{*ball};
    // Coarse, to keep the triangles, which are sewn one by one, few.
    ASSERT_TRUE(export_stl(stl, shapes, Millimetres{1.0}, true).has_value());
    const auto mesh = import_stl(stl);
    ASSERT_TRUE(mesh.has_value()) << mesh.error().message.text();
}

TEST_F(Interchange, StepImportRefusesAPartOutOfReach) {
    gp_Trsf far_away;
    far_away.SetTranslation(gp_Vec{2.0 * kImportReach.value(), 0.0, 0.0});
    const Shape placed = detail::ShapeAccess::wrap(
        detail::ShapeAccess::occt(cube()).Moved(TopLoc_Location{far_away}));
    const std::array<ExportObject, 1> written{
        ExportObject{.name = "Far", .layer = "Metal", .colour = kGold, .shape = placed}};
    const auto path = file("far.step");
    ASSERT_TRUE(export_step(path, written).has_value());
    const auto read = import_step(path);
    ASSERT_FALSE(read.has_value());
    expect_refused(read, GeometryErrorKind::InvalidArgument, path);
    EXPECT_NE(read.error().message.text().find("part 1 (Far)"), std::string::npos)
        << read.error().message.text();
}

// A STEP file can keep a part in another file, which the kernel would read
// from any path the file names, a network share included: such a file is
// refused before anything is read from the other.
TEST_F(Interchange, StepImportRefusesAFileThatRefersToAnother) {
    const auto path = file("main.step");
    {
        const auto document = detail::make_handle<TDocStd_Document>("MDTV-XCAF");
        XCAFDoc_DocumentTool::Set(document->Main(), false);
        const auto shapes = XCAFDoc_DocumentTool::ShapeTool(document->Main());
        const Shape held = cube();
        const TDF_Label assembly = shapes->NewShape();
        const TDF_Label part = shapes->AddShape(detail::ShapeAccess::occt(held), false);
        shapes->AddComponent(assembly, part, TopLoc_Location{});
        shapes->UpdateAssemblies();
        // The writer's multi-file mode puts the part in a file of its own.
        STEPCAFControl_Writer writer;
        ASSERT_TRUE(writer.Transfer(document, STEPControl_AsIs, ""));
        ASSERT_EQ(writer.Write(path.string().c_str()), IFSelect_RetDone);
        document->Main().Root().ForgetAllAttributes(true);
    }
    const auto files = std::distance(std::filesystem::directory_iterator{path.parent_path()},
                                     std::filesystem::directory_iterator{});
    ASSERT_EQ(files, 2);
    const auto read = import_step(path);
    expect_refused(read, GeometryErrorKind::InvalidArgument, path);
    ASSERT_FALSE(read.has_value());
    EXPECT_NE(read.error().message.text().find("refers to other files"), std::string::npos)
        << read.error().message.text();
}

TEST_F(Interchange, StepImportSkipsAByteOrderMark) {
    const auto plain = file("plain.step");
    const std::array<ExportObject, 1> written{
        ExportObject{.name = "Shank", .layer = "Metal", .colour = kGold, .shape = cube()}};
    ASSERT_TRUE(export_step(plain, written).has_value());
    const std::vector<char> bytes = bytes_of(plain);
    const auto marked = file("marked.step");
    write_text(marked, "\xEF\xBB\xBF" + std::string(bytes.begin(), bytes.end()));
    const auto read = import_step(marked);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->size(), 1U);
    EXPECT_EQ(read->front().name, "Shank");
}

TEST_F(Interchange, StepImportCleansTheNamesItReads) {
    // A right-to-left override (U+202E) in a name and in a layer: dropped,
    // so that neither reads in a list as something else.
    const auto path = file("spoofed.step");
    const std::array<ExportObject, 1> written{ExportObject{.name = "Shank\xE2\x80\xAE"
                                                                   "gpj.exe",
                                                           .layer = "Metal\xE2\x80\xAE",
                                                           .colour = kGold,
                                                           .shape = cube()}};
    ASSERT_TRUE(export_step(path, written).has_value());
    const auto read = import_step(path);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->size(), 1U);
    EXPECT_EQ(read->front().name, "Shankgpj.exe");
    EXPECT_EQ(read->front().layer, "Metal");
    EXPECT_EQ(read->front().colour, kGold);
}

TEST_F(Interchange, StepImportOverTheCapIsRefusedUnread) {
    // A valid file grown one byte past the cap (sparse: nothing is written
    // to the disk), refused before the parser sees it.
    const std::array<ExportObject, 1> written{
        ExportObject{.name = "Shank", .layer = "Metal", .colour = kGold, .shape = cube()}};
    const auto over = file("over.step");
    ASSERT_TRUE(export_step(over, written).has_value());
    std::filesystem::resize_file(over, kStepFileCap + 1);
    const auto read = import_step(over);
    expect_refused(read, GeometryErrorKind::InvalidArgument, over);
    EXPECT_NE(read.error().message.text().find("256 MiB"), std::string::npos)
        << read.error().message.text();
}

TEST(ColourChannel, RoundsAndClampsAChannel) {
    EXPECT_EQ(detail::colour_channel(0.0), 0);
    EXPECT_EQ(detail::colour_channel(1.0), 255);
    EXPECT_EQ(detail::colour_channel(0.5), 128);
    EXPECT_EQ(detail::colour_channel(-0.5), 0);
    EXPECT_EQ(detail::colour_channel(2.0), 255);
}

TEST(ColourChannel, MapsANanToZero) {
    // A NaN is never rounded: std::lround's result for one is unspecified,
    // and raises the invalid-operation flag. (On x86-64 it happens to give
    // a value whose low byte is 0, so the flag is what tells the two apart.)
    std::feclearexcept(FE_ALL_EXCEPT);
    EXPECT_EQ(detail::colour_channel(std::numeric_limits<double>::quiet_NaN()), 0);
    EXPECT_EQ(std::fetestexcept(FE_INVALID), 0);
}

TEST_F(Interchange, StepExportOfNothingIsRefused) {
    const auto path = file("nothing.step");
    expect_refused(export_step(path, {}), GeometryErrorKind::InvalidArgument, path);
    EXPECT_FALSE(std::filesystem::exists(path));
}

TEST_F(Interchange, BinaryStlOfABoxHoldsItsTwelveTriangles) {
    const auto path = file("box.stl");
    const std::array shapes{cube()};
    const auto exported = export_stl(path, shapes, kDeflection, true);
    ASSERT_TRUE(exported.has_value()) << exported.error().message.text();

    const std::vector<char> bytes = bytes_of(path);
    ASSERT_EQ(bytes.size(), kHeaderBytes + kCountBytes + (kTriangleBytes * 12));
    EXPECT_EQ(binary_count(bytes), 12U);
}

TEST_F(Interchange, AsciiStlStartsWithSolid) {
    const auto path = file("box.stl");
    const std::array shapes{cube()};
    const auto exported = export_stl(path, shapes, kDeflection, false);
    ASSERT_TRUE(exported.has_value()) << exported.error().message.text();

    const std::vector<char> bytes = bytes_of(path);
    EXPECT_EQ(std::string(bytes.begin(), bytes.end()).substr(0, 5), "solid");
}

TEST_F(Interchange, StlExportLeavesCurvesOut) {
    const Shape line =
        made(make_line(Point3{.x = 0.0, .y = 0.0, .z = 0.0}, Point3{.x = 5.0, .y = 0.0, .z = 0.0}));
    const auto path = file("curves.stl");
    const std::array curves{line};
    expect_refused(export_stl(path, curves, kDeflection, true), GeometryErrorKind::InvalidArgument,
                   path);
    EXPECT_FALSE(std::filesystem::exists(path));

    // With a solid beside it, the curve is left out and the solid written.
    const std::array mixed{line, cube()};
    ASSERT_TRUE(export_stl(path, mixed, kDeflection, true).has_value());
    EXPECT_EQ(binary_count(bytes_of(path)), 12U);
}

TEST_F(Interchange, StlExportRefusesADeflectionBelowTheFloor) {
    const auto path = file("fine.stl");
    const std::array shapes{cube()};
    const Millimetres too_fine{kDeflectionFloor.value() / 2.0};
    const auto exported = export_stl(path, shapes, too_fine, true);
    ASSERT_FALSE(exported.has_value());
    EXPECT_EQ(exported.error().kind, GeometryErrorKind::InvalidArgument);
}

TEST_F(Interchange, StlImportOfABoxIsAClosedSolid) {
    for (const bool binary : {true, false}) {
        const auto path = file(binary ? "binary.stl" : "ascii.stl");
        const std::array shapes{cube()};
        ASSERT_TRUE(export_stl(path, shapes, kDeflection, binary).has_value());

        const auto read = import_stl(path);
        ASSERT_TRUE(read.has_value()) << read.error().message.text();
        EXPECT_TRUE(is_solids(*read));
        expect_volume(*read, 1000.0);
    }
}

// A closed STL file is built without sewing, and the import says so.
TEST_F(Interchange, StlImportReportsHowItBuiltTheShape) {
    const auto path = file("box.stl");
    const std::array shapes{cube()};
    ASSERT_TRUE(export_stl(path, shapes, kDeflection, true).has_value());
    const auto read = import_stl(path, Interrupt::never());
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_EQ(read->report.triangles, 12U);
    EXPECT_EQ(read->report.shells, 1U);
    EXPECT_EQ(read->report.boundary_edges, 0U);
    EXPECT_FALSE(read->report.sewn);
    expect_volume(read->shape, 1000.0);
}

TEST_F(Interchange, StlImportOfOneTriangleIsAnOpenFace) {
    // Keywords in capitals and a number with a `+`, as some writers have it.
    const auto path = file("triangle.stl");
    write_text(path,
               "SOLID one\n"
               "FACET NORMAL 0 0 1\nOUTER LOOP\n"
               "VERTEX 0 0 0\nVERTEX +1.0e+00 0 0\nVertex 0 1 0\n"
               "ENDLOOP\nENDFACET\nENDSOLID one\n");
    const auto read = import_stl(path);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_FALSE(is_solids(*read));
}

// Sewing compares every free edge with every other, so many coincident
// triangles would hold it for hours: before the dedupe, 500 did not finish
// in 15 minutes. A triangle met again, in any corner order, is dropped.
TEST_F(Interchange, StlImportDropsATriangleItHasMet) {
    const std::array<std::string_view, 3> orders{"vertex 0 0 0\nvertex 1 0 0\nvertex 0 1 0\n",
                                                 "vertex 1 0 0\nvertex 0 1 0\nvertex 0 0 0\n",
                                                 "vertex 0 1 0\nvertex 0 0 0\nvertex 1 0 0\n"};
    std::string text = "solid same\n";
    for (std::size_t index = 0; index < 3000; ++index) {
        text += std::format("facet normal 0 0 1\nouter loop\n{}endloop\nendfacet\n",
                            orders.at(index % orders.size()));
    }
    text += "endsolid same\n";
    const auto path = file("same.stl");
    write_text(path, text);
    const auto read = import_stl(path);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    int faces = 0;
    for (TopExp_Explorer face{detail::ShapeAccess::occt(*read), TopAbs_FACE}; face.More();
         face.Next()) {
        ++faces;
    }
    EXPECT_EQ(faces, 1);
}

// No surface has an edge with three sides: such a file is refused before
// sewing, which would compare them all.
TEST_F(Interchange, StlImportRefusesAnEdgeOfThreeTriangles) {
    const auto path = file("pages.stl");
    write_text(path,
               "solid pages\n"
               "facet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 1 0 0\nvertex 0 1 0\n"
               "endloop\nendfacet\n"
               "facet normal 0 0 -1\nouter loop\nvertex 0 0 0\nvertex 1 0 0\nvertex 0 -1 0\n"
               "endloop\nendfacet\n"
               "facet normal 0 1 0\nouter loop\nvertex 0 0 0\nvertex 1 0 0\nvertex 0 0 1\n"
               "endloop\nendfacet\n"
               "endsolid pages\n");
    const auto read = import_stl(path);
    expect_refused(read, GeometryErrorKind::InvalidArgument, path);
    ASSERT_FALSE(read.has_value());
    EXPECT_NE(read.error().message.text().find("more than two triangles"), std::string::npos)
        << read.error().message.text();
}

// A triangle with two corners in one cell of the grid, apart by more than
// the tolerance, is a surface: the edge it has on its neighbour's side is
// counted once, not once for each of the two corners.
TEST_F(Interchange, StlImportCountsAnEdgeOnceWhenTwoCornersShareACell) {
    const auto path = file("cell.stl");
    write_text(path,
               "solid cell\n"
               "facet normal 0 0 0\nouter loop\nvertex 0.00049 0.00049 0.00049\n"
               "vertex -0.00049 -0.00049 -0.00049\nvertex 10 0 0\nendloop\nendfacet\n"
               "facet normal 0 0 0\nouter loop\nvertex 0.00049 0.00049 0.00049\n"
               "vertex 10 0 0\nvertex 0 10 0\nendloop\nendfacet\n"
               "endsolid cell\n");
    const auto read = import_stl(path);
    EXPECT_TRUE(read.has_value()) << read.error().message.text();
}

TEST_F(Interchange, StlImportSewsOverASliverItLeavesOut) {
    // A 10 mm cube whose top is split through E, half a micrometre inside
    // edge AB: triangle AEB, thinner than the modeling tolerance, is left
    // out, and sewing closes the gap it leaves.
    const auto vertex = [](double x, double y, double z) {
        return std::format("vertex {} {} {}\n", x, y, z);
    };
    const auto facet = [](const std::string& a, const std::string& b, const std::string& c) {
        return "facet normal 0 0 0\nouter loop\n" + a + b + c + "endloop\nendfacet\n";
    };
    const std::string top_a = vertex(0, 0, 10);
    const std::string top_b = vertex(10, 0, 10);
    const std::string top_c = vertex(10, 10, 10);
    const std::string top_d = vertex(0, 10, 10);
    const std::string top_e = vertex(5, 0.0005, 10);
    const std::string low_a = vertex(0, 0, 0);
    const std::string low_b = vertex(10, 0, 0);
    const std::string low_c = vertex(10, 10, 0);
    const std::string low_d = vertex(0, 10, 0);
    const std::string text =
        "solid sliver\n" + facet(top_a, top_e, top_b) + facet(top_e, top_c, top_b) +
        facet(top_e, top_d, top_c) + facet(top_e, top_a, top_d) + facet(low_a, low_c, low_b) +
        facet(low_a, low_d, low_c) + facet(low_a, low_b, top_b) + facet(low_a, top_b, top_a) +
        facet(low_b, low_c, top_c) + facet(low_b, top_c, top_b) + facet(low_c, low_d, top_d) +
        facet(low_c, top_d, top_c) + facet(low_d, low_a, top_a) + facet(low_d, top_a, top_d) +
        "endsolid sliver\n";
    const auto path = file("sliver.stl");
    write_text(path, text);
    const auto read = import_stl(path);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_TRUE(is_solids(*read));
    const auto enclosed = volume(*read);
    ASSERT_TRUE(enclosed.has_value());
    EXPECT_NEAR(*enclosed, 1000.0, 0.01);
}

TEST_F(Interchange, StlImportOverTheCapIsRefusedUnread) {
    // A binary file that says it has one triangle too many, of the size
    // that bears it out: refused from its header.
    const auto binary = file("binary.stl");
    {
        std::ofstream out{binary, std::ios::binary};
        const std::array<char, kHeaderBytes> header{};
        out.write(header.data(), static_cast<std::streamsize>(header.size()));
        auto count = static_cast<std::uint32_t>(kStlTriangleCap + 1);
        for (std::size_t index = 0; index < kCountBytes; ++index) {
            constexpr unsigned kBitsPerByte = 8;
            constexpr std::uint32_t kLowByte = 0xFF;
            out.put(static_cast<char>(count & kLowByte));
            count >>= kBitsPerByte;
        }
    }
    std::filesystem::resize_file(
        binary, kHeaderBytes + kCountBytes + (kTriangleBytes * (kStlTriangleCap + 1)));
    const auto read = import_stl(binary);
    expect_refused(read, GeometryErrorKind::InvalidArgument, binary);
    EXPECT_NE(read.error().message.text().find(std::to_string(kStlTriangleCap)), std::string::npos)
        << read.error().message.text();

    // An ASCII file too large to be under the cap.
    const auto ascii = file("ascii.stl");
    write_text(ascii, "solid big\n");
    std::filesystem::resize_file(ascii, kStlTriangleCap * 1024);
    expect_refused(import_stl(ascii), GeometryErrorKind::InvalidArgument, ascii);
}

TEST_F(Interchange, MalformedFilesAreRefused) {
    const auto missing = file("missing.stl");
    expect_refused(import_stl(missing), GeometryErrorKind::InvalidArgument, missing);
    expect_refused(import_step(file("missing.step")), GeometryErrorKind::InvalidArgument,
                   file("missing.step"));

    const auto empty_stl = file("empty.stl");
    const auto empty_step = file("empty.step");
    write_text(empty_stl, "");
    write_text(empty_step, "");
    expect_refused(import_stl(empty_stl), GeometryErrorKind::InvalidArgument, empty_stl);
    expect_refused(import_step(empty_step), GeometryErrorKind::InvalidArgument, empty_step);

    // A binary STL cut off before its first triangle ends.
    const auto truncated = file("truncated.stl");
    const std::array shapes{cube()};
    ASSERT_TRUE(export_stl(truncated, shapes, kDeflection, true).has_value());
    std::filesystem::resize_file(truncated, kHeaderBytes + kCountBytes + (kTriangleBytes / 2));
    expect_refused(import_stl(truncated), GeometryErrorKind::InvalidArgument, truncated);

    const auto garbage = file("garbage.step");
    write_text(garbage, "This is not a STEP file.\nISO-10303-21 is not here either.\n");
    expect_refused(import_step(garbage), GeometryErrorKind::InvalidArgument, garbage);

    // ASCII files that start well and go wrong.
    const std::array<std::string_view, 5> broken{
        // A vertex with two numbers.
        "solid a\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 1 0\nvertex 0 1 0\n"
        "endloop\nendfacet\nendsolid a\n",
        // A facet with two vertices.
        "solid a\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 1 0 0\n"
        "endloop\nendfacet\nendsolid a\n",
        // A corner beyond the import reach.
        "solid a\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex 1e9 0 0\nvertex 0 1 0\n"
        "endloop\nendfacet\nendsolid a\n",
        // A corner that is not a number.
        "solid a\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex nan 0 0\nvertex 0 1 0\n"
        "endloop\nendfacet\nendsolid a\n",
        // A number with two signs.
        "solid a\nfacet normal 0 0 1\nouter loop\nvertex 0 0 0\nvertex +-1 0 0\nvertex 0 1 0\n"
        "endloop\nendfacet\nendsolid a\n"};
    for (std::size_t index = 0; index < broken.size(); ++index) {
        const auto path = file(std::format("broken-{}.stl", index));
        write_text(path, broken.at(index));
        expect_refused(import_stl(path), GeometryErrorKind::InvalidArgument, path);
    }
    const auto no_triangles = file("empty-solid.stl");
    write_text(no_triangles, "solid nothing\nendsolid nothing\n");
    expect_refused(import_stl(no_triangles), GeometryErrorKind::InvalidArgument, no_triangles);

    // A directory is not a file.
    const auto directory = file("folder.stl");
    std::filesystem::create_directory(directory);
    expect_refused(import_stl(directory), GeometryErrorKind::InvalidArgument, directory);
}

}  // namespace
}  // namespace lilivy::geometry
