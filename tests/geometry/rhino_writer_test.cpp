// SPDX-License-Identifier: GPL-3.0-or-later
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_NurbsConvert.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRep_Builder.hxx>
#include <GProp_GProps.hxx>
#include <Geom2d_BSplineCurve.hxx>
#include <Geom2d_Curve.hxx>
#include <Geom2d_Line.hxx>
#include <GeomConvert.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Geom_Curve.hxx>
#include <Geom_Line.hxx>
#include <Geom_RectangularTrimmedSurface.hxx>
#include <Geom_Surface.hxx>
#include <Geom_SurfaceOfLinearExtrusion.hxx>
#include <Geom_ToroidalSurface.hxx>
#include <NCollection_Array1.hxx>
#include <Precision.hxx>
#include <Standard_Handle.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp.hxx>
#include <gp_Ax3.hxx>
#include <gp_Dir.hxx>
#include <gp_Dir2d.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Pnt2d.hxx>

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
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/fillet.hpp"
#include "lilivy/geometry/gem.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/rhino.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "make_handle.hpp"
#include "rhino_include.hpp"
#include "rhino_out.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {
namespace {

using core::Millimetres;
using core::Point3;
using core::Rgb;
using core::Vector3;

// Volumes back from the file, against the shape's own: a shape of planes
// alone to `kExact` of it, a curved one, its faces' NURBS forms
// integrated, to `kCurved`.
constexpr double kExact = 1e-6;
constexpr double kCurved = 1e-4;

constexpr Rgb kGold{.red = 212, .green = 175, .blue = 55};
constexpr Rgb kSilver{.red = 192, .green = 192, .blue = 192};

constexpr Vector3 kUp{.x = 0.0, .y = 0.0, .z = 1.0};
constexpr Point3 kOrigin{.x = 0.0, .y = 0.0, .z = 0.0};

Shape made(std::expected<Shape, GeometryError> shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.has_value() ? std::move(shape).value() : detail::ShapeAccess::wrap(TopoDS_Shape{});
}

Shape cube() { return made(make_box(Millimetres{10.0}, Millimetres{10.0}, Millimetres{10.0})); }

Shape ball() { return made(make_sphere(kOrigin, Millimetres{5.0})); }

Shape rod() { return made(make_cylinder(kOrigin, kUp, Millimetres{3.0}, Millimetres{8.0})); }

/// A cube with a hole through it.
Shape pierced() {
    const std::array tools{made(make_cylinder(Point3{.x = 5.0, .y = 5.0, .z = -1.0}, kUp,
                                              Millimetres{2.0}, Millimetres{12.0}))};
    return made(boolean_difference(cube(), tools));
}

/// A cube with every edge rounded.
Shape rounded() {
    std::vector<EdgeId> edges;
    constexpr std::uint32_t kCubeEdges = 12;
    for (std::uint32_t edge = 0; edge < kCubeEdges; ++edge) {
        edges.emplace_back(edge);
    }
    return made(fillet(cube(), edges, Millimetres{1.0}));
}

Shape gem() {
    const auto size = core::GemSize::diameter(Millimetres{6.5});
    EXPECT_TRUE(size.has_value());
    const auto stone = core::Gem::make(core::Cut::RoundBrilliant, size.value(),
                                       core::GemMaterial::Diamond, core::Frame::world());
    EXPECT_TRUE(stone.has_value());
    return made(make_gem(stone.value()));
}

double volume_of(const Shape& shape) {
    const auto enclosed = volume(shape);
    EXPECT_TRUE(enclosed.has_value()) << enclosed.error().message.text();
    return enclosed.value_or(0.0);
}

double length_of(const Shape& shape) {
    GProp_GProps properties;
    BRepGProp::LinearProperties(detail::ShapeAccess::occt(shape), properties);
    return properties.Mass();
}

ExportObject object(std::string name, std::string layer, Rgb colour, Shape shape) {
    return ExportObject{
        .name = std::move(name), .layer = std::move(layer), .colour = colour, .shape = shape};
}

/// Each test's own directory, removed after it.
class RhinoExport : public ::testing::Test {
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

    /// The files in the test's directory.
    [[nodiscard]] std::size_t files() const {
        return static_cast<std::size_t>(
            std::distance(std::filesystem::directory_iterator{directory_},
                          std::filesystem::directory_iterator{}));
    }

    /// `objects` written to `name` and read back, failing the test if
    /// either is refused.
    RhinoImport round_trip(std::span<const ExportObject> objects,
                           std::string_view name = "design.3dm") {
        const auto path = file(name);
        const auto written = export_3dm(path, objects, RhinoExportOptions{}, Interrupt::never());
        EXPECT_TRUE(written.has_value()) << written.error().message.text();
        auto read = import_3dm(path, Interrupt::never());
        EXPECT_TRUE(read.has_value()) << read.error().message.text();
        return read.has_value() ? std::move(read).value() : RhinoImport{};
    }

    /// That one `shape` comes back a solid of its volume, to `relative`,
    /// with its name, layer and colour, and nothing left out.
    void expect_round_trip(const Shape& shape, double relative) {
        const std::array written{object("Piece", "Metal", kGold, shape)};
        const RhinoImport read = round_trip(written);
        ASSERT_EQ(read.objects.size(), 1U);
        const ImportedObject& back = read.objects.front();
        EXPECT_TRUE(is_solids(back.shape));
        const double expected = volume_of(shape);
        EXPECT_NEAR(volume_of(back.shape), expected, expected * relative);
        EXPECT_EQ(back.name, "Piece");
        EXPECT_EQ(back.layer, "Metal");
        EXPECT_EQ(back.colour, kGold);
        EXPECT_TRUE(read.report.left_out.empty())
            << (read.report.left_out.empty() ? "" : read.report.left_out.front().text());
        EXPECT_EQ(read.report.unit_scale, 1.0);
    }

    /// That `written`, exported over a file `name` that was there, is
    /// refused, naming the file and saying `what`, and that the file is
    /// left as it was, alone in the directory.
    void expect_refused_leaving(std::string_view name, std::span<const ExportObject> written,
                                std::string_view what) {
        const auto path = file(name);
        std::ofstream{path} << "kept";
        const auto refused = export_3dm(path, written, RhinoExportOptions{}, Interrupt::never());
        ASSERT_FALSE(refused.has_value());
        EXPECT_EQ(refused.error().kind, GeometryErrorKind::InvalidArgument)
            << refused.error().message.text();
        EXPECT_NE(refused.error().message.text().find(name), std::string::npos)
            << refused.error().message.text();
        EXPECT_NE(refused.error().message.text().find(what), std::string::npos)
            << refused.error().message.text();
        std::ifstream in{path};
        const std::string kept{std::istreambuf_iterator<char>{in},
                               std::istreambuf_iterator<char>{}};
        EXPECT_EQ(kept, "kept");
        EXPECT_EQ(files(), 1U);
    }

private:
    std::filesystem::path directory_;
};

/// The model in the file at `path`, read whole by openNURBS.
bool model_of(const std::filesystem::path& path, ONX_Model& model) {
    std::ifstream in{path, std::ios::binary};
    const std::vector<char> bytes{std::istreambuf_iterator<char>{in},
                                  std::istreambuf_iterator<char>{}};
    ON_Read3dmBufferArchive archive{bytes.size(), bytes.data(), false, 0, 0};
    return !bytes.empty() && model.Read(archive);
}

// --- Round trips --------------------------------------------------------------

TEST_F(RhinoExport, RoundTripsABox) { expect_round_trip(cube(), kExact); }

TEST_F(RhinoExport, RoundTripsASphereThroughItsSeamAndPoles) { expect_round_trip(ball(), kCurved); }

TEST_F(RhinoExport, RoundTripsACylinder) { expect_round_trip(rod(), kCurved); }

TEST_F(RhinoExport, RoundTripsABooleanDifference) { expect_round_trip(pierced(), kCurved); }

TEST_F(RhinoExport, RoundTripsAFilletedBox) { expect_round_trip(rounded(), kCurved); }

TEST_F(RhinoExport, RoundTripsAGem) { expect_round_trip(gem(), kExact); }

TEST_F(RhinoExport, WritesBrepsOpenNurbsFindsValidAndSolid) {
    const std::array written{
        object("Box", "A", kGold, cube()),        object("Ball", "A", kGold, ball()),
        object("Rod", "A", kGold, rod()),         object("Pierced", "A", kGold, pierced()),
        object("Rounded", "A", kGold, rounded()), object("Gem", "A", kGold, gem())};
    const auto path = file("all.3dm");
    const auto exported = export_3dm(path, written, RhinoExportOptions{}, Interrupt::never());
    ASSERT_TRUE(exported.has_value()) << exported.error().message.text();
    ONX_Model model;
    ASSERT_TRUE(model_of(path, model));
    std::size_t breps = 0;
    ONX_ModelComponentIterator each{model, ON_ModelComponent::Type::ModelGeometry};
    for (const ON_ModelComponent* component = each.FirstComponent(); component != nullptr;
         component = each.NextComponent()) {
        const auto* const geometry = ON_ModelGeometryComponent::Cast(component);
        ASSERT_NE(geometry, nullptr);
        const ON_Brep* const brep = ON_Brep::Cast(geometry->Geometry(nullptr));
        ASSERT_NE(brep, nullptr);
        ON_wString log_text;
        ON_TextLog log{log_text};
        EXPECT_TRUE(brep->IsValid(&log)) << ON_String{log_text}.Array();
        EXPECT_TRUE(brep->IsSolid());
        ++breps;
    }
    EXPECT_EQ(breps, written.size());
}

TEST_F(RhinoExport, JoinsTrimsTheKernelHoldsMeetingOnlyWithinItsTolerance) {
    // A square plate whose first edge runs 1e-7 off its corners, in space
    // and on the face: within the kernel's tolerance, but past the 1e-10
    // openNURBS asks for between one trim's end and the next one's start.
    BRepBuilderAPI_MakePolygon square{gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 0.0, 0.0},
                                      gp_Pnt{10.0, 10.0, 0.0}, gp_Pnt{0.0, 10.0, 0.0}, true};
    BRepBuilderAPI_MakeFace plate{gp_Pln{gp::XOY()}, square.Wire(), true};
    ASSERT_TRUE(plate.IsDone());
    const TopoDS_Face face = plate.Face();
    constexpr double kOff = 1e-7;
    const TopoDS_Edge first = TopoDS::Edge(TopExp_Explorer{face, TopAbs_EDGE}.Current());
    const double tolerance = kModelingTolerance.value();
    const BRep_Builder builder;
    builder.UpdateEdge(first,
                       detail::make_handle_as<Geom_Curve, Geom_Line>(gp_Pnt{0.0, kOff, 0.0},
                                                                     gp_Dir{1.0, 0.0, 0.0}),
                       tolerance);
    builder.UpdateEdge(
        first,
        detail::make_handle_as<Geom2d_Curve, Geom2d_Line>(gp_Pnt2d{0.0, kOff}, gp_Dir2d{1.0, 0.0}),
        face, tolerance);
    for (TopExp_Explorer corner{first, TopAbs_VERTEX}; corner.More(); corner.Next()) {
        builder.UpdateVertex(TopoDS::Vertex(corner.Current()), tolerance);
    }
    const std::array written{object("Plate", "Metal", kGold, detail::ShapeAccess::wrap(face))};
    const RhinoImport read = round_trip(written);
    ASSERT_EQ(read.objects.size(), 1U);
    EXPECT_EQ(read.objects.front().name, "Plate");
}

/// The parameter curve of an edge made straight from `from` to `to` on a
/// face, as the kernel's conversion would leave it, a spline over `length`.
opencascade::handle<Geom2d_Curve> straight(const gp_Pnt2d& from, const gp_Pnt2d& to,
                                           double length) {
    NCollection_Array1<gp_Pnt2d> poles(1, 2);
    poles(1) = from;
    poles(2) = to;
    NCollection_Array1<double> knots(1, 2);
    knots(1) = 0.0;
    knots(2) = length;
    NCollection_Array1<int> ends(1, 2);
    ends.Init(2);
    return detail::make_handle_as<Geom2d_Curve, Geom2d_BSplineCurve>(poles, knots, ends, 1);
}

// Two trims whose ends the kernel holds within its tolerance are joined. Ends
// further apart are not: openNURBS lets a trim end a few microns off its edge,
// so the file would hold it moved there, and nothing would tell (#162).
TEST_F(RhinoExport, RefusesALoopThatDoesNotCloseOnItsFace) {
    constexpr double kSide = 10.0;
    for (const auto& [gap, closes] : {std::pair{0.0, true}, std::pair{1e-7, true},
                                      std::pair{3e-3, false}, std::pair{1.0, false}}) {
        BRepBuilderAPI_MakePolygon square{gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{kSide, 0.0, 0.0},
                                          gp_Pnt{kSide, kSide, 0.0}, gp_Pnt{0.0, kSide, 0.0}, true};
        BRepBuilderAPI_MakeFace plate{gp_Pln{gp::XOY()}, square.Wire(), true};
        ASSERT_TRUE(plate.IsDone());
        // As splines, with nothing left for the writer to convert; then the
        // first edge's curve on the face stops short of its corner.
        BRepBuilderAPI_NurbsConvert converted{plate.Face(), true};
        const TopoDS_Face face = TopoDS::Face(converted.Shape());
        const TopoDS_Edge first = TopoDS::Edge(TopExp_Explorer{face, TopAbs_EDGE}.Current());
        BRep_Builder{}.UpdateEdge(first,
                                  straight(gp_Pnt2d{0.0, 0.0}, gp_Pnt2d{kSide - gap, 0.0}, kSide),
                                  face, kModelingTolerance.value());
        core::Message failure;
        const auto brep = detail::brep_of_nurbs(face, failure);
        EXPECT_EQ(brep != nullptr, closes) << "a gap of " << gap << " mm: " << failure.text();
        if (brep != nullptr) {
            EXPECT_TRUE(brep->IsValid());
        } else {
            EXPECT_NE(failure.text().find("edges cannot be made to meet"), std::string::npos)
                << failure.text();
        }
    }
}

/// A closed curve, wavy and not a circle, as a spline with a period.
opencascade::handle<Geom_BSplineCurve> wavy_ring(double radius, double height) {
    constexpr int kPoints = 7;
    NCollection_Array1<gp_Pnt> poles(1, kPoints);
    for (int index = 1; index <= kPoints; ++index) {
        const double around = 2.0 * std::numbers::pi * (index - 1) / kPoints;
        const double out = radius * (1.0 + (0.1 * std::cos(3.0 * around)));
        poles(index) = gp_Pnt{out * std::cos(around), out * std::sin(around), height};
    }
    NCollection_Array1<double> knots(1, kPoints + 1);
    NCollection_Array1<int> times(1, kPoints + 1);
    times.Init(1);
    for (int index = 1; index <= knots.Length(); ++index) {
        knots(index) = index - 1.0;
    }
    return detail::make_handle<Geom_BSplineCurve>(poles, knots, times, 3, true);
}

/// The furthest a point of `brep`'s one face, at a grid of its parameters
/// over `surface`'s face from (`u1`, `v1`) to (`u2`, `v2`), lies from the
/// same of `surface`: the writer keeps a spline's parameters.
double worst_apart(const ON_Brep& brep, const Geom_Surface& surface,
                   const std::array<double, 4>& over) {
    constexpr int kSteps = 12;
    const auto& [u1, u2, v1, v2] = over;
    double worst = 0.0;
    for (int along = 0; along <= kSteps; ++along) {
        for (int across = 0; across <= kSteps; ++across) {
            const double u = u1 + ((u2 - u1) * along / kSteps);
            const double v = v1 + ((v2 - v1) * across / kSteps);
            const ON_3dPoint made = brep.m_S[0]->PointAt(u, v);
            worst = std::max(worst, surface.Value(u, v).Distance(gp_Pnt{made.x, made.y, made.z}));
        }
    }
    return worst;
}

// A face of a periodic spline surface may start anywhere, and run across the
// end of a period: the kernel converts no boundary of one that does (#161).
// Each is a part of a wavy tube 8 mm high, in the first period and off it,
// across its end, all the way round, and through the other direction.
TEST_F(RhinoExport, RoundTripsAFaceAcrossThePeriodOfASplineSurface) {
    constexpr double kPeriod = 7.0;
    constexpr double kHeight = 8.0;
    const auto profile = wavy_ring(5.0, 0.0);
    const auto tube = detail::make_handle_as<Geom_Surface, Geom_SurfaceOfLinearExtrusion>(
        profile, gp_Dir{0.0, 0.0, 1.0});
    const opencascade::handle<Geom_Surface> spline = GeomConvert::SurfaceToBSplineSurface(
        detail::make_handle_as<Geom_Surface, Geom_RectangularTrimmedSurface>(tube, 0.0, kHeight,
                                                                             false));
    ASSERT_TRUE(spline->IsUPeriodic());
    for (const std::string_view kind : {"spline", "extruded", "part"}) {
        for (const auto& [from, to] :
             {std::pair{0.0, 1.0}, std::pair{1.2, 1.5}, std::pair{0.75, 1.25}, std::pair{-0.3, 0.2},
              std::pair{5.9, 6.4}, std::pair{0.5, 1.5}, std::pair{-0.4, 0.6}}) {
            SCOPED_TRACE(std::format("{} from {} to {} of the period", kind, from, to));
            const std::array<double, 4> over{from * kPeriod, to * kPeriod, 0.0, kHeight};
            // A file may also name the part of a surface that its face is on.
            const auto surface =
                kind == "extruded" ? tube
                : kind == "part"
                    ? detail::make_handle_as<Geom_Surface, Geom_RectangularTrimmedSurface>(
                          spline, over[0], over[1], over[2], over[3])
                    : spline;
            BRepBuilderAPI_MakeFace face{surface, over[0], over[1],
                                         over[2], over[3], Precision::Confusion()};
            ASSERT_TRUE(face.IsDone());
            const std::array written{
                object("Tube", "Metal", kGold, detail::ShapeAccess::wrap(face.Face()))};
            const RhinoImport read = round_trip(written);
            ASSERT_EQ(read.objects.size(), 1U);
            EXPECT_TRUE(read.report.left_out.empty());
            core::Message failure;
            const auto brep = detail::brep_of(face.Face(), failure);
            ASSERT_NE(brep, nullptr) << failure.text();
            EXPECT_EQ(brep->m_F.Count(), 1);
            // Written off the first period, a face goes back to it.
            const double turns = brep->m_S[0]->Domain(0).Includes(0.5 * (over[0] + over[1]))
                                     ? 0.0
                                     : std::floor(from);
            EXPECT_LT(worst_apart(*brep, *surface,
                                  {over[0] - (turns * kPeriod), over[1] - (turns * kPeriod),
                                   over[2], over[3]}),
                      1e-9);
        }
    }
}

// The sides of a narrow strip's gap are a large part of its range, and it is
// as near as on a wide one: the kernel takes it, and so does the writer.
TEST_F(RhinoExport, JoinsTheEndsOfANarrowFace) {
    constexpr double kWide = 0.05;
    constexpr double kLong = 10.0;
    constexpr double kOff = 5e-4;
    BRepBuilderAPI_MakePolygon outline{gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{kLong, 0.0, 0.0},
                                       gp_Pnt{kLong, kWide, 0.0}, gp_Pnt{0.0, kWide, 0.0}, true};
    BRepBuilderAPI_MakeFace plate{gp_Pln{gp::XOY()}, outline.Wire(), true};
    ASSERT_TRUE(plate.IsDone());
    BRepBuilderAPI_NurbsConvert converted{plate.Face(), true};
    const TopoDS_Face face = TopoDS::Face(converted.Shape());
    const TopoDS_Edge first = TopoDS::Edge(TopExp_Explorer{face, TopAbs_EDGE}.Current());
    const double tolerance = kModelingTolerance.value();
    const BRep_Builder builder;
    builder.UpdateEdge(first, straight(gp_Pnt2d{0.0, kOff}, gp_Pnt2d{kLong, kOff}, kLong), face,
                       tolerance);
    for (TopExp_Explorer corner{first, TopAbs_VERTEX}; corner.More(); corner.Next()) {
        builder.UpdateVertex(TopoDS::Vertex(corner.Current()), tolerance);
    }
    ASSERT_TRUE(BRepCheck_Analyzer{face}.IsValid());
    core::Message failure;
    const auto brep = detail::brep_of(face, failure);
    ASSERT_NE(brep, nullptr) << failure.text();
    EXPECT_TRUE(brep->IsValid());
}

// Where no face goes all the way round its surface, none is sewn: sheets that
// lie side by side in the same object stay apart.
TEST_F(RhinoExport, LeavesTheOtherSheetsOfAnObjectApart) {
    const auto tube = detail::make_handle_as<Geom_Surface, Geom_SurfaceOfLinearExtrusion>(
        wavy_ring(5.0, 0.0), gp_Dir{0.0, 0.0, 1.0});
    TopoDS_Compound sheets;
    const BRep_Builder builder;
    builder.MakeCompound(sheets);
    builder.Add(sheets,
                BRepBuilderAPI_MakeFace{tube, 5.0, 8.0, 0.0, 8.0, Precision::Confusion()}.Face());
    for (const double from : {20.0, 30.0}) {
        BRepBuilderAPI_MakePolygon square{gp_Pnt{from, 0.0, 0.0}, gp_Pnt{from + 10.0, 0.0, 0.0},
                                          gp_Pnt{from + 10.0, 10.0, 0.0}, gp_Pnt{from, 10.0, 0.0},
                                          true};
        builder.Add(sheets, BRepBuilderAPI_MakeFace{square.Wire(), true}.Face());
    }
    core::Message failure;
    const auto brep = detail::brep_of(sheets, failure);
    ASSERT_NE(brep, nullptr) << failure.text();
    EXPECT_EQ(brep->m_F.Count(), 3);
    EXPECT_EQ(brep->m_E.Count(), 12) << "four edges each";
}

// The same for a ring whose profile closes: a face may cross the period's end
// around the ring, around its section, or both.
TEST_F(RhinoExport, RoundTripsAFaceAcrossBothPeriodsOfATorus) {
    constexpr double kTurn = 2.0 * std::numbers::pi;
    const auto torus = GeomConvert::SurfaceToBSplineSurface(
        detail::make_handle_as<Geom_Surface, Geom_ToroidalSurface>(gp_Ax3{}, 10.0, 2.0));
    ASSERT_TRUE(torus->IsUPeriodic() && torus->IsVPeriodic());
    constexpr std::array<std::pair<double, double>, 3> kSpans{
        {{0.0, 1.0}, {0.75, 1.25}, {0.5, 1.5}}};
    for (const auto& [u1, u2] : kSpans) {
        for (const auto& [v1, v2] : kSpans) {
            SCOPED_TRACE(std::format("{} to {} round, {} to {} of the section", u1, u2, v1, v2));
            BRepBuilderAPI_MakeFace face{torus,      u1 * kTurn, u2 * kTurn,
                                         v1 * kTurn, v2 * kTurn, Precision::Confusion()};
            ASSERT_TRUE(face.IsDone());
            const std::array written{
                object("Ring", "Metal", kGold, detail::ShapeAccess::wrap(face.Face()))};
            const RhinoImport read = round_trip(written);
            ASSERT_EQ(read.objects.size(), 1U);
            EXPECT_TRUE(read.report.left_out.empty());
            core::Message failure;
            const auto brep = detail::brep_of(face.Face(), failure);
            ASSERT_NE(brep, nullptr) << failure.text();
            EXPECT_LT(worst_apart(*brep, *torus, {u1 * kTurn, u2 * kTurn, v1 * kTurn, v2 * kTurn}),
                      1e-9);
        }
    }
}

TEST_F(RhinoExport, WritesCurvesThatComeBackAsWiresOfEqualLength) {
    const std::array corners{Point3{.x = 0.0, .y = 0.0, .z = 0.0},
                             Point3{.x = 10.0, .y = 0.0, .z = 0.0},
                             Point3{.x = 10.0, .y = 5.0, .z = 2.0}};
    const std::array written{
        object("Line", "Curves", kGold, made(make_line(corners[0], corners[1]))),
        object("Circle", "Curves", kGold, made(make_circle(kOrigin, kUp, Millimetres{4.0}))),
        object("Polyline", "Curves", kGold, made(make_polyline(corners, true)))};
    const RhinoImport read = round_trip(written);
    ASSERT_EQ(read.objects.size(), written.size());
    for (std::size_t index = 0; index < written.size(); ++index) {
        const Shape& back = read.objects[index].shape;
        EXPECT_EQ(read.objects[index].name, written[index].name);
        EXPECT_TRUE((TopExp_Explorer{detail::ShapeAccess::occt(back), TopAbs_WIRE}.More()));
        const double expected = length_of(written[index].shape);
        EXPECT_NEAR(length_of(back), expected, expected * kExact) << written[index].name;
    }
    EXPECT_EQ(read.report.curves, written.size());
}

// --- The file -----------------------------------------------------------------

TEST_F(RhinoExport, WritesARhino7ArchiveInMillimetres) {
    const std::array written{object("Box", "Metal", kGold, cube())};
    const auto path = file("box.3dm");
    ASSERT_TRUE(export_3dm(path, written, RhinoExportOptions{}, Interrupt::never()).has_value());
    ONX_Model model;
    ASSERT_TRUE(model_of(path, model));
    EXPECT_EQ(model.m_3dm_file_version, kRhino7Archive);
    const ON_3dmUnitsAndTolerances& units = model.m_settings.m_ModelUnitsAndTolerances;
    EXPECT_EQ(units.m_unit_system.UnitSystem(), ON::LengthUnitSystem::Millimeters);
    EXPECT_EQ(units.m_absolute_tolerance, kModelingTolerance.value());
}

TEST_F(RhinoExport, WritesARhino8ArchiveWhenAsked) {
    const std::array written{object("Box", "Metal", kGold, cube())};
    const auto path = file("box.3dm");
    ASSERT_TRUE(export_3dm(path, written, RhinoExportOptions{.archive_version = kRhino8Archive},
                           Interrupt::never())
                    .has_value());
    ONX_Model model;
    ASSERT_TRUE(model_of(path, model));
    EXPECT_EQ(model.m_3dm_file_version, kRhino8Archive);
}

TEST_F(RhinoExport, RefusesAnotherArchiveVersion) {
    const std::array written{object("Box", "Metal", kGold, cube())};
    const auto path = file("box.3dm");
    const auto refused =
        export_3dm(path, written, RhinoExportOptions{.archive_version = 60}, Interrupt::never());
    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error().kind, GeometryErrorKind::InvalidArgument);
    EXPECT_NE(refused.error().message.text().find("box.3dm"), std::string::npos);
    EXPECT_EQ(files(), 0U);
}

TEST_F(RhinoExport, ReplacesAFileThere) {
    const auto path = file("box.3dm");
    std::ofstream{path} << "not a model";
    const std::array written{object("Box", "Metal", kGold, cube())};
    ASSERT_TRUE(export_3dm(path, written, RhinoExportOptions{}, Interrupt::never()).has_value());
    EXPECT_TRUE(import_3dm(path, Interrupt::never()).has_value());
    EXPECT_EQ(files(), 1U);  // No staged file left beside it.
}

// --- Layers, names and colours ------------------------------------------------

TEST_F(RhinoExport, NestsALayerPathAndKeepsAnObjectsOwnColour) {
    const std::array written{object("Shank", "Metal::Shank", kGold, cube()),
                             object("Head", "Metal::Shank", kSilver, ball()),
                             object("Bail", "Metal", kGold, rod())};
    const RhinoImport read = round_trip(written);
    ASSERT_EQ(read.objects.size(), written.size());
    for (std::size_t index = 0; index < written.size(); ++index) {
        EXPECT_EQ(read.objects[index].name, written[index].name);
        EXPECT_EQ(read.objects[index].layer, written[index].layer);
        EXPECT_EQ(read.objects[index].colour, written[index].colour) << written[index].name;
    }
}

TEST_F(RhinoExport, WritesOneLayerForEachLevelUnderTheOneAbove) {
    const std::array written{object("Shank", "Metal::Shank", kGold, cube()),
                             object("Bail", "Metal", kSilver, rod())};
    const auto path = file("layers.3dm");
    ASSERT_TRUE(export_3dm(path, written, RhinoExportOptions{}, Interrupt::never()).has_value());
    ONX_Model model;
    ASSERT_TRUE(model_of(path, model));
    std::vector<std::string> names;
    ON_UUID metal = ON_nil_uuid;
    ON_UUID above_shank = ON_nil_uuid;
    ONX_ModelComponentIterator each{model, ON_ModelComponent::Type::Layer};
    for (const ON_ModelComponent* component = each.FirstComponent(); component != nullptr;
         component = each.NextComponent()) {
        const ON_Layer* const layer = ON_Layer::Cast(component);
        ASSERT_NE(layer, nullptr);
        const std::string name{ON_String{layer->Name()}.Array()};
        names.push_back(name);
        if (name == "Metal") {
            metal = layer->Id();
            // The colour of the first object on it or below it.
            EXPECT_EQ(layer->Color(), ON_Color(kGold.red, kGold.green, kGold.blue));
        }
        if (name == "Shank") {
            above_shank = layer->ParentLayerId();
        }
    }
    EXPECT_EQ(names, (std::vector<std::string>{"Metal", "Shank"}));
    EXPECT_EQ(ON_UuidCompare(&metal, &above_shank), 0);
}

TEST_F(RhinoExport, MakesNamesRhinoTakes) {
    const std::array written{object("[old] ring ", "  Gems ::::Pave", kGold, cube()),
                             object("", "", kGold, rod())};
    const RhinoImport read = round_trip(written, "names.3dm");
    ASSERT_EQ(read.objects.size(), written.size());
    EXPECT_EQ(read.objects[0].name, "^[old] ring");
    EXPECT_EQ(read.objects[0].layer, "Gems::Pave");
    // Unnamed, as the reader names an object the file leaves unnamed.
    EXPECT_EQ(read.objects[1].name, "names 2");
    EXPECT_EQ(read.objects[1].layer, "Default");
}

// Rhino takes sibling layers whose names differ only in capitals for one: both
// are kept, the second under a number openNURBS picks, and that is told
// (#163).
TEST_F(RhinoExport, TellsOfALayerRhinoHoldsUnderAnotherName) {
    const std::array written{
        object("Shank", "Metal::Gold", kGold, cube()), object("Bail", "Metal::gold", kGold, rod()),
        object("Head", "Metal::gold", kGold, cube()), object("Stone", "Gems::gold", kGold, ball())};
    const auto path = file("capitals.3dm");
    const auto report = export_3dm(path, written, RhinoExportOptions{}, Interrupt::never());
    ASSERT_TRUE(report.has_value()) << report.error().message.text();
    ASSERT_EQ(report->renamed.size(), 1U);
    EXPECT_EQ(report->renamed.front().text(),
              R"(layer "Metal::gold" is written as "gold 03": Rhino does not tell capitals from )"
              "small letters in layer names");
    const auto read = import_3dm(path, Interrupt::never());
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    std::vector<std::string> layers;
    std::ranges::transform(read->objects, std::back_inserter(layers), &ImportedObject::layer);
    EXPECT_EQ(layers, (std::vector<std::string>{"Metal::Gold", "Metal::gold 03", "Metal::gold 03",
                                                "Gems::gold"}));
}

TEST_F(RhinoExport, TellsOfNoLayerWhenEachKeepsItsName) {
    const std::array written{object("Shank", " Metal ::[Gold]", kGold, cube()),
                             object("Bail", "metal ring", kGold, rod())};
    const auto report =
        export_3dm(file("names.3dm"), written, RhinoExportOptions{}, Interrupt::never());
    ASSERT_TRUE(report.has_value()) << report.error().message.text();
    EXPECT_TRUE(report->renamed.empty());
}

// --- Refusals -----------------------------------------------------------------

TEST_F(RhinoExport, RefusesNothingToWrite) {
    const auto refused =
        export_3dm(file("empty.3dm"), {}, RhinoExportOptions{}, Interrupt::never());
    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error().kind, GeometryErrorKind::InvalidArgument);
    EXPECT_NE(refused.error().message.text().find("empty.3dm"), std::string::npos);
    EXPECT_EQ(files(), 0U);
}

TEST_F(RhinoExport, RefusesAnObjectOfFacesAndLooseCurvesAndWritesNothing) {
    TopoDS_Compound both;
    const BRep_Builder builder;
    builder.MakeCompound(both);
    builder.Add(both, detail::ShapeAccess::occt(cube()));
    builder.Add(both,
                detail::ShapeAccess::occt(made(make_line(Point3{.x = 20.0, .y = 0.0, .z = 0.0},
                                                         Point3{.x = 30.0, .y = 0.0, .z = 0.0}))));
    const std::array written{object("Box", "Metal", kGold, cube()),
                             object("Mixed", "Metal", kGold, detail::ShapeAccess::wrap(both))};
    expect_refused_leaving("mixed.3dm", written, "'Mixed' holds faces and curves");
}

TEST_F(RhinoExport, RefusesAShapeOpenNurbsFindsInvalidAndWritesNothing) {
    // A square plate with a slit in it: a hole whose wire runs along one
    // edge and back. The kernel holds it; openNURBS takes an edge met twice
    // in one loop for a seam, which it allows on a face's outer boundary
    // only. No shape of ours is made so: it stands in for what openNURBS
    // finds wrong in a shape the kernel takes.
    BRepBuilderAPI_MakePolygon square{gp_Pnt{0.0, 0.0, 0.0}, gp_Pnt{10.0, 0.0, 0.0},
                                      gp_Pnt{10.0, 10.0, 0.0}, gp_Pnt{0.0, 10.0, 0.0}, true};
    BRepBuilderAPI_MakeFace plate{square.Wire(), true};
    ASSERT_TRUE(plate.IsDone());
    const TopoDS_Edge slit =
        BRepBuilderAPI_MakeEdge{gp_Pnt{3.0, 5.0, 0.0}, gp_Pnt{7.0, 5.0, 0.0}}.Edge();
    TopoDS_Wire there_and_back;
    const BRep_Builder builder;
    builder.MakeWire(there_and_back);
    builder.Add(there_and_back, slit);
    builder.Add(there_and_back, slit.Reversed());
    BRepBuilderAPI_MakeFace slit_plate{plate.Face(), there_and_back};
    ASSERT_TRUE(slit_plate.IsDone());
    const std::array written{
        object("Slit", "Metal", kGold, detail::ShapeAccess::wrap(slit_plate.Face()))};
    expect_refused_leaving("slit.3dm", written, "'Slit' is not valid in Rhino's terms");
}

// What cannot be converted here is a design of the user's, and not a file
// from elsewhere: why is told in their language, so it is no verbatim text.
TEST_F(RhinoExport, SaysWhyAnObjectIsRefusedInATextToTranslate) {
    TopoDS_Compound nothing;
    BRep_Builder{}.MakeCompound(nothing);
    const gp_Pnt middle{0.0, 0.0, 0.0};
    BRepBuilderAPI_MakeWire fork{BRepBuilderAPI_MakeEdge{middle, gp_Pnt{5.0, 0.0, 0.0}}.Edge(),
                                 BRepBuilderAPI_MakeEdge{middle, gp_Pnt{0.0, 5.0, 0.0}}.Edge(),
                                 BRepBuilderAPI_MakeEdge{middle, gp_Pnt{0.0, 0.0, 5.0}}.Edge()};
    ASSERT_TRUE(fork.IsDone());
    const std::array<std::pair<TopoDS_Shape, std::string_view>, 2> refusals{
        {{nothing, "holds no face and no curve"},
         {fork.Wire(), "has a curve that branches, which no one Rhino curve follows"}}};
    for (const auto& [shape, why] : refusals) {
        const std::array written{object("Odd", "Metal", kGold, detail::ShapeAccess::wrap(shape))};
        const auto refused =
            export_3dm(file("odd.3dm"), written, RhinoExportOptions{}, Interrupt::never());
        ASSERT_FALSE(refused.has_value());
        std::vector<std::string> looked_up;
        const std::string told = refused.error().message.text([&looked_up](const char* english) {
            looked_up.emplace_back(english);
            return std::string{english};
        });
        EXPECT_NE(told.find(why), std::string::npos) << told;
        EXPECT_NE(std::ranges::find(looked_up, why), looked_up.end()) << told;
    }
}

TEST_F(RhinoExport, StopsWhenAskedToAndWritesNothing) {
    std::stop_source source;
    source.request_stop();
    const Interrupt stopped{source.get_token()};
    const std::array written{object("Box", "Metal", kGold, cube())};
    const auto refused = export_3dm(file("box.3dm"), written, RhinoExportOptions{}, stopped);
    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error().kind, GeometryErrorKind::Cancelled) << refused.error().message.text();
    EXPECT_EQ(files(), 0U);
}

}  // namespace
}  // namespace lilivy::geometry
