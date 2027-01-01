// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/native.hpp"

#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <BinTools.hxx>
#include <BinTools_FormatVersion.hxx>
#include <Geom_Line.hxx>
#include <NCollection_IndexedMap.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <gtest/gtest.h>

#include <array>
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
#include <span>
#include <sstream>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/gem.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "make_handle.hpp"
#include "shape_access.hpp"
#include "unfinished.hpp"

namespace lilivy::geometry {
namespace {

using core::LayerId;
using core::LayerTable;
using core::Millimetres;
using core::Point3;
using core::Rgb;
using core::Vector3;

constexpr double kPi = std::numbers::pi;
constexpr double kRelative = 1e-6;
constexpr Millimetres kDeflection{0.1};
constexpr Rgb kRose{.red = 232, .green = 178, .blue = 160};
constexpr Rgb kRuby{.red = 155, .green = 17, .blue = 30};
constexpr Rgb kBlue{.red = 40, .green = 90, .blue = 200};

// The container: an 8-byte magic, a 4-byte version, an 8-byte manifest
// length, the manifest, then the shape table.
constexpr std::size_t kMagicBytes = 8;
constexpr std::size_t kVersionBytes = 4;
constexpr std::size_t kLengthBytes = 8;
constexpr std::size_t kHeaderBytes = kMagicBytes + kVersionBytes + kLengthBytes;
constexpr unsigned kBitsPerByte = 8;

Shape made(const std::expected<Shape, GeometryError>& shape) {
    EXPECT_TRUE(shape.has_value()) << shape.error().message.text();
    return shape.value_or(detail::ShapeAccess::wrap(BRepPrimAPI_MakeBox{1.0, 1.0, 1.0}.Shape()));
}

Shape cube() { return made(make_box(Millimetres{10.0}, Millimetres{10.0}, Millimetres{10.0})); }

Shape torus() {
    return made(make_torus(Point3{.x = 40.0, .y = 0.0, .z = 0.0},
                           Vector3{.x = 0.0, .y = 0.0, .z = 1.0}, Millimetres{10.0},
                           Millimetres{3.0}));
}

Shape circle() {
    return made(make_circle(Point3{.x = 0.0, .y = 0.0, .z = 20.0},
                            Vector3{.x = 0.0, .y = 0.0, .z = 1.0}, Millimetres{8.0}));
}

constexpr double kTorusVolume = 2.0 * kPi * kPi * 10.0 * 3.0 * 3.0;

int edge_count(const Shape& shape) {
    NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> edges;
    TopExp::MapShapes(detail::ShapeAccess::occt(shape), TopAbs_EDGE, edges);
    return edges.Extent();
}

void expect_volume(const Shape& shape, double expected) {
    const auto enclosed = volume(shape);
    ASSERT_TRUE(enclosed.has_value()) << enclosed.error().message.text();
    EXPECT_NEAR(*enclosed, expected, expected * kRelative);
}

void push(Document& document, std::expected<Edit, GeometryError> edit) {
    ASSERT_TRUE(edit.has_value()) << edit.error().message.text();
    ASSERT_TRUE(document.push(*std::move(edit)).has_value());
}

LayerId add_layer(Document& document, std::string name, Rgb colour) {
    EXPECT_TRUE(document.push(Edit::add_layer(std::move(name), colour)).has_value());
    return document.layers().layers().back().id;
}

/// A design that uses every field the format keeps: three layers, the first
/// renamed and recoloured, one hidden and current, one locked with an
/// object on it; a solid of 18k rose gold, a plain curved solid and a curve.
Document design() {
    Document document;
    EXPECT_TRUE(document.push(Edit::rename_layer(LayerTable::kDefaultLayer, "Metal")));
    EXPECT_TRUE(document.push(Edit::set_layer_colour(LayerTable::kDefaultLayer, kRose)));
    const LayerId stones = add_layer(document, "Stones", kRuby);
    const LayerId guides = add_layer(document, "Guides", kBlue);
    push(document, Edit::add_object("Shank", LayerTable::kDefaultLayer, cube(), kDeflection,
                                    core::Metal{.alloy = core::Alloy::Gold18kRose}));
    push(document, Edit::add_object("Stone", stones, torus(), kDeflection));
    push(document, Edit::add_object("Guide", guides, circle(), kDeflection));
    EXPECT_TRUE(document.push(Edit::set_layer_visible(stones, false)));
    EXPECT_TRUE(document.push(Edit::set_layer_locked(guides, true)));
    EXPECT_TRUE(document.push(Edit::set_current_layer(stones)));
    return document;
}

/// The gem of the golden version 3 file: a 6.5 mm round ruby with a culet,
/// off the origin and tilted, so that every number the format keeps of a
/// gem is one no default would give.
core::Gem stone() {
    const auto frame = core::Frame::make(Point3{.x = 12.0, .y = -4.5, .z = 7.25},
                                         Vector3{.x = 0.0, .y = 1.0, .z = 2.0},
                                         Vector3{.x = 1.0, .y = 0.0, .z = 0.0});
    core::ProportionValues values = core::standard_proportions(core::Cut::RoundBrilliant).values();
    values.culet = 0.02;
    const auto proportions = core::Proportions::make(values);
    const auto size = core::GemSize::diameter(Millimetres{6.5});
    EXPECT_TRUE(frame.has_value() && proportions.has_value() && size.has_value());
    const auto gem = core::Gem::make(core::Cut::RoundBrilliant, size.value(),
                                     core::GemMaterial::Ruby, frame.value(), proportions.value());
    EXPECT_TRUE(gem.has_value());
    return gem.value();
}

/// `design()` with `stone()` added on its Stones layer: what format
/// version 3 adds.
Document design_with_gem() {
    Document document = design();
    push(document, Edit::add_gem("Round 6.50 mm Ruby", document.layers().layers()[1].id, stone(),
                                 kDeflection));
    return document;
}

/// The name of the layer `object` is on.
std::string layer_name(const Document& document, const Object& object) {
    const auto layer = document.layers().layer(object.layer);
    EXPECT_TRUE(layer.has_value());
    return layer ? layer->get().name : std::string{};
}

/// The Shank's role in `design()`, which a version 1 file cannot hold.
constexpr core::ObjectRole kShankRole{core::Metal{.alloy = core::Alloy::Gold18kRose}};

/// That `read` is `design()`, read back, with the Shank `shank`, and with
/// `count` objects in all (`design_with_gem()` has a fourth).
void expect_design(const Document& read, const core::ObjectRole& shank = kShankRole,
                   std::size_t count = 3) {
    const auto layers = read.layers().layers();
    ASSERT_EQ(layers.size(), 3U);
    EXPECT_EQ(layers[0].name, "Metal");
    EXPECT_EQ(layers[0].colour, kRose);
    EXPECT_TRUE(layers[0].visible);
    EXPECT_FALSE(layers[0].locked);
    EXPECT_EQ(layers[1].name, "Stones");
    EXPECT_EQ(layers[1].colour, kRuby);
    EXPECT_FALSE(layers[1].visible);
    EXPECT_FALSE(layers[1].locked);
    EXPECT_EQ(layers[2].name, "Guides");
    EXPECT_EQ(layers[2].colour, kBlue);
    EXPECT_TRUE(layers[2].visible);
    EXPECT_TRUE(layers[2].locked);
    EXPECT_EQ(read.layers().current(), layers[1].id);

    const auto objects = read.model().objects();
    ASSERT_EQ(objects.size(), count);
    EXPECT_EQ(objects[0].name, "Shank");
    EXPECT_EQ(layer_name(read, objects[0]), "Metal");
    expect_volume(objects[0].shape, 1000.0);
    EXPECT_EQ(edge_count(objects[0].shape), 12);
    EXPECT_EQ(objects[0].role, shank);
    EXPECT_EQ(objects[1].role, core::ObjectRole{core::Plain{}});
    EXPECT_EQ(objects[2].role, core::ObjectRole{core::Plain{}});
    EXPECT_EQ(objects[1].name, "Stone");
    EXPECT_EQ(layer_name(read, objects[1]), "Stones");
    expect_volume(objects[1].shape, kTorusVolume);
    EXPECT_EQ(edge_count(objects[1].shape), edge_count(torus()));
    EXPECT_EQ(objects[2].name, "Guide");
    EXPECT_EQ(layer_name(read, objects[2]), "Guides");
    EXPECT_FALSE(is_solids(objects[2].shape));
    EXPECT_EQ(edge_count(objects[2].shape), 1);
    // Drawn: meshed for display as they were read.
    EXPECT_FALSE(objects[0].mesh.triangles.empty());
    EXPECT_FALSE(objects[1].mesh.triangles.empty());
    EXPECT_FALSE(objects[2].edges.edges.empty());

    EXPECT_FALSE(read.can_undo());
    EXPECT_FALSE(read.can_redo());
    EXPECT_TRUE(read.is_clean());
}

/// That `read`'s last object is `stone()`, read back on the Stones layer:
/// its cut, material, size and proportions exactly, its frame to the last
/// bits a renormalisation can move, and its solid the solid of its facets.
void expect_gem(const Document& read) {
    const Object& object = read.model().objects().back();
    EXPECT_EQ(object.name, "Round 6.50 mm Ruby");
    EXPECT_EQ(layer_name(read, object), "Stones");
    const auto* gem = std::get_if<core::Gem>(&object.role);
    ASSERT_NE(gem, nullptr);
    const core::Gem expected = stone();
    EXPECT_EQ(gem->cut(), expected.cut());
    EXPECT_EQ(gem->material(), expected.material());
    EXPECT_TRUE(gem->size().is_diameter());
    EXPECT_EQ(gem->size().length().value(), expected.size().length().value());
    EXPECT_EQ(gem->proportions().values().culet, expected.proportions().values().culet);
    EXPECT_EQ(gem->proportions().values().crown_angle.value(),
              expected.proportions().values().crown_angle.value());
    constexpr double kBits = 1e-15;
    EXPECT_NEAR(gem->frame().origin().y, expected.frame().origin().y, kBits);
    EXPECT_NEAR(gem->frame().z().z, expected.frame().z().z, kBits);
    EXPECT_NEAR(gem->frame().x().x, expected.frame().x().x, kBits);
    expect_volume(object.shape, core::volume(core::facets(expected)));
    EXPECT_FALSE(object.mesh.triangles.empty());
}

/// A gem of each of `cuts`, 6 mm long at its standard ratio, each apart from
/// the last and tilted.
Document design_of_cuts(std::span<const core::Cut> cuts) {
    Document document;
    for (const core::Cut cut : cuts) {
        const auto along = static_cast<double>(document.model().objects().size());
        constexpr double kApart = 10.0;
        const auto frame = core::Frame::make(Point3{.x = kApart * along, .y = -3.0, .z = 1.0},
                                             Vector3{.x = 0.2, .y = 0.1, .z = 1.0},
                                             Vector3{.x = 1.0, .y = 0.5, .z = 0.0});
        const auto size = core::GemSize::diameter(Millimetres{6.0});
        const auto gem =
            core::Gem::make(cut, size.value(), core::GemMaterial::Sapphire, frame.value());
        push(document, Edit::add_gem(std::string{core::facts(cut).key}, LayerTable::kDefaultLayer,
                                     gem.value(), kDeflection));
    }
    return document;
}

/// The cuts of `v3-cuts.lilivy`, which the version 3 writer saved before the
/// facets of the fancy brilliants were laid anew.
constexpr std::array kCutsOfVersion3{core::Cut::Oval, core::Cut::Marquise, core::Cut::Heart};

/// The cuts of `v4-cuts.lilivy`: every one whose facets version 4 laid anew.
constexpr std::array kCutsOfVersion4{core::Cut::Oval, core::Cut::Pear, core::Cut::Marquise,
                                     core::Cut::Cushion, core::Cut::Heart};

/// That `read` holds a gem of each of `cuts`, each on the solid that is made
/// of it today.
void expect_cuts(const Document& read, std::span<const core::Cut> cuts) {
    const auto& objects = read.model().objects();
    ASSERT_EQ(objects.size(), cuts.size());
    for (std::size_t index = 0; index < cuts.size(); ++index) {
        SCOPED_TRACE(objects[index].name);
        const auto* gem = std::get_if<core::Gem>(&objects[index].role);
        ASSERT_NE(gem, nullptr);
        EXPECT_EQ(gem->cut(), cuts[index]);
        EXPECT_TRUE(is_solid_of(objects[index].shape, *gem).value_or(false));
        EXPECT_FALSE(objects[index].mesh.triangles.empty());
    }
    EXPECT_TRUE(read.is_clean());
}

std::string bytes_of(const std::filesystem::path& path) {
    std::ifstream file{path, std::ios::binary};
    return {std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

void write_bytes(const std::filesystem::path& path, std::string_view bytes) {
    std::ofstream file{path, std::ios::binary | std::ios::trunc};
    file << bytes;
}

std::string little_endian(std::uint64_t value, std::size_t count) {
    std::string bytes;
    for (std::size_t index = 0; index < count; ++index) {
        constexpr std::uint64_t kByteMask = 0xFF;
        bytes.push_back(static_cast<char>(value & kByteMask));
        value >>= kBitsPerByte;
    }
    return bytes;
}

std::uint64_t number_at(std::string_view bytes, std::size_t at, std::size_t count) {
    std::uint64_t value = 0;
    for (std::size_t index = count; index > 0; --index) {
        value = (value << kBitsPerByte) | static_cast<unsigned char>(bytes.at(at + index - 1));
    }
    return value;
}

/// A document file taken apart: its version, its manifest, and the bytes
/// after the manifest (the shape table).
struct Parts {
    std::uint64_t version;
    std::string manifest;
    std::string shapes;
};

Parts split(std::string_view file) {
    const std::uint64_t length = number_at(file, kMagicBytes + kVersionBytes, kLengthBytes);
    return Parts{.version = number_at(file, kMagicBytes, kVersionBytes),
                 .manifest = std::string{file.substr(kHeaderBytes, length)},
                 .shapes = std::string{file.substr(kHeaderBytes + length)}};
}

std::string join(const Parts& parts) {
    return std::string{"LILIVY\x1A\0", kMagicBytes} + little_endian(parts.version, kVersionBytes) +
           little_endian(parts.manifest.size(), kLengthBytes) + parts.manifest + parts.shapes;
}

/// `text` with its one `from` made `to`.
std::string replaced(std::string text, std::string_view from, std::string_view to) {
    const auto at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) {
        text.replace(at, from.size(), to);
    }
    return text;
}

/// A shape table holding `shape` alone, written as the writer writes one.
std::string shape_table(const TopoDS_Shape& shape) {
    std::ostringstream blob;
    BinTools::Write(shape, blob, false, false, BinTools_FormatVersion_VERSION_4);
    const std::string bytes = std::move(blob).str();
    return little_endian(1, kLengthBytes) + little_endian(bytes.size(), kLengthBytes) + bytes;
}

/// A manifest of `count` layers and no object.
std::string manifest_of_layers(std::size_t count) {
    std::string layers;
    for (std::size_t index = 0; index < count; ++index) {
        layers += std::format(
            R"({}{{"name": "L{}", "colour": [1, 2, 3], "visible": true, "locked": false}})",
            index == 0 ? "" : ", ", index);
    }
    return std::format(R"({{"format": "lilivy", "app": "test", "units": "mm", "layers": [{}], )"
                       R"("current_layer": 0, "objects": []}})",
                       layers);
}

/// That `result` failed as `InvalidArgument`, with a message that names
/// `file` and says `why`.
void expect_refused(const std::expected<Document, GeometryError>& result,
                    const std::filesystem::path& file, std::string_view why) {
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().kind, GeometryErrorKind::InvalidArgument)
        << result.error().message.text();
    EXPECT_NE(result.error().message.text().find(file.filename().string()), std::string::npos)
        << result.error().message.text();
    EXPECT_NE(result.error().message.text().find(why), std::string::npos)
        << result.error().message.text();
}

std::filesystem::path golden(std::uint32_t version) {
    return std::filesystem::path{LILIVY_TEST_DATA_DIR} / "native" /
           std::format("v{}.lilivy", version);
}

/// Each test's own directory, removed after it.
class Native : public ::testing::Test {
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

    /// The bytes of a saved document of one cube on the Default layer.
    [[nodiscard]] std::string saved_cube() const {
        Document document;
        push(document, Edit::add_object("Box", LayerTable::kDefaultLayer, cube(), kDeflection));
        const auto path = file("cube.lilivy");
        const auto saved = save_document(path, document);
        EXPECT_TRUE(saved.has_value()) << saved.error().message.text();
        return bytes_of(path);
    }

    /// The bytes of a saved document of one 6.5 mm round diamond, standard
    /// in every proportion, on the Default layer.
    [[nodiscard]] std::string saved_gem() const {
        const auto size = core::GemSize::diameter(Millimetres{6.5});
        const auto gem = core::Gem::make(core::Cut::RoundBrilliant, size.value(),
                                         core::GemMaterial::Diamond, core::Frame::world());
        Document document;
        push(document, Edit::add_gem("Gem", LayerTable::kDefaultLayer, gem.value(), kDeflection));
        const auto path = file("gem.lilivy");
        const auto saved = save_document(path, document);
        EXPECT_TRUE(saved.has_value()) << saved.error().message.text();
        return bytes_of(path);
    }

    /// Writes `bytes` to a file named `name` and loads it.
    [[nodiscard]] std::expected<Document, GeometryError> load_bytes(std::string_view name,
                                                                    std::string_view bytes) const {
        write_bytes(file(name), bytes);
        return load_document(file(name), kDeflection);
    }

private:
    std::filesystem::path directory_;
};

TEST_F(Native, RoundTripKeepsLayersAndObjects) {
    const Document written = design();
    const auto path = file("ring.lilivy");
    const auto saved = save_document(path, written);
    ASSERT_TRUE(saved.has_value()) << saved.error().message.text();
    EXPECT_EQ(unfinished_in(path.parent_path()), 0U);

    const auto read = load_document(path, kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    expect_design(*read);
}

TEST_F(Native, LoadingStopsWhenAskedTo) {
    const auto path = file("ring.lilivy");
    ASSERT_TRUE(save_document(path, design()).has_value());
    std::stop_source source;
    const Interrupt interrupt{source.get_token()};
    const auto read = load_document(path, kDeflection, interrupt);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    EXPECT_GE(interrupt.fraction(), 0.5);  // The shapes are read and some meshed.
    source.request_stop();
    const auto stopped = load_document(path, kDeflection, interrupt);
    ASSERT_FALSE(stopped.has_value());
    EXPECT_EQ(stopped.error().kind, GeometryErrorKind::Cancelled);
    EXPECT_EQ(stopped.error().message.text(), "the opening of ring.lilivy was cancelled");
}

// A locked layer refuses objects added to it: the reader adds them before
// it locks the layer, so a design with one reads back.
TEST_F(Native, ALockedLayerWithObjectsLoads) {
    Document written;
    push(written, Edit::add_object("Box", LayerTable::kDefaultLayer, cube(), kDeflection));
    ASSERT_TRUE(written.push(Edit::set_layer_locked(LayerTable::kDefaultLayer, true)));
    const auto path = file("locked.lilivy");
    ASSERT_TRUE(save_document(path, written).has_value());

    const auto read = load_document(path, kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->model().objects().size(), 1U);
    EXPECT_TRUE(read->layers().layers()[0].locked);
}

TEST_F(Native, AnEmptyDocumentRoundTrips) {
    const auto path = file("empty.lilivy");
    ASSERT_TRUE(save_document(path, Document{}).has_value());
    const auto read = load_document(path, kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->layers().layers().size(), 1U);
    EXPECT_EQ(read->layers().layers()[0].name, "Default");
    EXPECT_TRUE(read->model().objects().empty());
}

// Every format version has a file written by the version that introduced
// it, read by every later one: a reader that drops an old version fails
// here.
// Version 1 held no metal: every object reads back plain.
TEST_F(Native, ReadsTheVersion1GoldenFile) {
    const auto read = load_document(golden(1), kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    expect_design(*read, core::Plain{});
}

TEST_F(Native, ReadsTheVersion2GoldenFile) {
    const auto read = load_document(golden(2), kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    expect_design(*read);
}

TEST_F(Native, ReadsTheVersion3GoldenFile) {
    const auto read = load_document(golden(3), kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    expect_design(*read, kShankRole, 4);
    expect_gem(*read);
}

// A gem is saved with its solid and read back as the same stone on the same
// solid (ADR022).
TEST_F(Native, RoundTripKeepsAGem) {
    const auto path = file("gem.lilivy");
    ASSERT_TRUE(save_document(path, design_with_gem()).has_value());
    const auto read = load_document(path, kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    expect_design(*read, kShankRole, 4);
    expect_gem(*read);
}

// A fancy cut needs nothing version 3 lacks: an oval's length and width
// are a size the format already keeps, and its solid is checked as any
// gem's is.
TEST_F(Native, RoundTripKeepsAnOval) {
    const auto size = core::GemSize::length_width(Millimetres{7.0}, Millimetres{5.0});
    ASSERT_TRUE(size.has_value());
    const auto oval = core::Gem::make(core::Cut::Oval, size.value(), core::GemMaterial::Sapphire,
                                      core::Frame::world());
    ASSERT_TRUE(oval.has_value());
    Document document = design();
    push(document, Edit::add_gem("Oval 7.00 × 5.00 mm Sapphire", document.layers().layers()[1].id,
                                 oval.value(), kDeflection));
    const auto path = file("oval.lilivy");
    ASSERT_TRUE(save_document(path, document).has_value());
    const auto read = load_document(path, kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    const Object& object = read->model().objects().back();
    const auto* gem = std::get_if<core::Gem>(&object.role);
    ASSERT_NE(gem, nullptr);
    EXPECT_EQ(gem->cut(), core::Cut::Oval);
    EXPECT_FALSE(gem->size().is_diameter());
    EXPECT_EQ(gem->size().length().value(), 7.0);
    EXPECT_EQ(gem->size().width().value(), 5.0);
    expect_volume(object.shape, core::volume(core::facets(oval.value())));
}

// Nor do a step cut and a cabochon: their proportions are the seven
// numbers every gem keeps, read as their family reads them, and a
// cabochon's dome is checked against its solid as a faceted gem's corners
// are.
TEST_F(Native, RoundTripKeepsAnEmeraldAndACabochon) {
    const auto size = core::GemSize::length_width(Millimetres{8.0}, Millimetres{6.0});
    ASSERT_TRUE(size.has_value());
    const auto emerald = core::Gem::make(core::Cut::Emerald, size.value(),
                                         core::GemMaterial::Emerald, core::Frame::world());
    const auto cabochon = core::Gem::make(core::Cut::OvalCabochon, size.value(),
                                          core::GemMaterial::Quartz, core::Frame::world());
    ASSERT_TRUE(emerald.has_value() && cabochon.has_value());
    Document document = design();
    const core::LayerId stones = document.layers().layers()[1].id;
    push(document, Edit::add_gem("Emerald", stones, emerald.value(), kDeflection));
    push(document, Edit::add_gem("Cabochon", stones, cabochon.value(), kDeflection));
    const auto path = file("step-and-dome.lilivy");
    ASSERT_TRUE(save_document(path, document).has_value());
    const auto read = load_document(path, kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    const auto& objects = read->model().objects();
    ASSERT_GE(objects.size(), 2U);
    const Object& first = objects[objects.size() - 2];
    const Object& second = objects.back();
    const auto* step = std::get_if<core::Gem>(&first.role);
    const auto* dome = std::get_if<core::Gem>(&second.role);
    ASSERT_NE(step, nullptr);
    ASSERT_NE(dome, nullptr);
    EXPECT_TRUE(*step == emerald.value());
    EXPECT_TRUE(*dome == cabochon.value());
    expect_volume(first.shape, core::volume(emerald.value()));
    expect_volume(second.shape, core::volume(cabochon.value()));

    // A dome edited higher in the file is no longer its solid's.
    const auto bytes = [&path] {
        std::ifstream in{path, std::ios::binary};
        return std::string{std::istreambuf_iterator<char>{in}, {}};
    }();
    Parts parts = split(bytes);
    parts.manifest = replaced(parts.manifest, R"("crown_angle": 70)", R"("crown_angle": 80)");
    expect_refused(load_bytes("higher.lilivy", join(parts)), file("higher.lilivy"),
                   "objects[4]'s shape is not the solid of its gem");
}

// A solid that does not enclose what its gem's facets do is refused: an
// edited file cannot carry a false carat.
TEST_F(Native, RefusesAGemWhoseSolidDisagrees) {
    Parts parts = split(saved_gem());
    parts.manifest = replaced(parts.manifest, R"("table": 0.56)", R"("table": 0.6)");
    expect_refused(load_bytes("table.lilivy", join(parts)), file("table.lilivy"),
                   "objects[0]'s shape is not the solid of its gem");
}

// Nor can it turn a gem away from its solid: with its frame's z and x
// swapped, the gem encloses the same volume, but its corners are not the
// solid's.
TEST_F(Native, RefusesAGemTurnedAwayFromItsSolid) {
    Parts parts = split(saved_gem());
    parts.manifest = replaced(parts.manifest, R"("z": [)", R"("swapped": [)");
    parts.manifest = replaced(parts.manifest, R"("x": [)", R"("z": [)");
    parts.manifest = replaced(parts.manifest, R"("swapped": [)", R"("x": [)");
    expect_refused(load_bytes("turned.lilivy", join(parts)), file("turned.lilivy"),
                   "objects[0]'s shape is not the solid of its gem");
}

TEST_F(Native, RefusesAnUnknownCutOrGemMaterialByName) {
    Parts parts = split(saved_gem());
    Parts cut = parts;
    cut.manifest = replaced(cut.manifest, R"("cut": "round")", R"("cut": "trillion")");
    expect_refused(load_bytes("cut.lilivy", join(cut)), file("cut.lilivy"),
                   R"(the manifest's objects[0].gem.cut is no cut this version knows: "trillion")");
    Parts capital = parts;
    capital.manifest = replaced(capital.manifest, R"("cut": "round")", R"("cut": "Round")");
    expect_refused(load_bytes("capital.lilivy", join(capital)), file("capital.lilivy"),
                   R"(objects[0].gem.cut is no cut this version knows: "Round")");
    Parts material = parts;
    material.manifest =
        replaced(material.manifest, R"("material": "diamond")", R"("material": "glass")");
    expect_refused(
        load_bytes("glass.lilivy", join(material)), file("glass.lilivy"),
        R"(the manifest's objects[0].gem.material is no gem material this version knows: "glass")");
}

// What `core::Gem::make` refuses is refused, by what it is.
TEST_F(Native, RefusesAGemTheCoreRefuses) {
    const Parts parts = split(saved_gem());
    const std::vector<std::pair<std::string, std::string>> edits{
        // A brilliant's proportions on a step cut.
        {R"("cut": "emerald")",
         "objects[0]'s gem has proportions outside the ranges its cut holds"},
        {R"("metal": "18k-rose")", "objects[0] is both metal and a gem"},
    };
    Parts emerald = parts;
    emerald.manifest = replaced(emerald.manifest, R"("cut": "round")", edits[0].first);
    expect_refused(load_bytes("emerald.lilivy", join(emerald)), file("emerald.lilivy"),
                   edits[0].second);
    Parts both = parts;
    both.manifest = replaced(both.manifest, R"("metal": null)", edits[1].first);
    expect_refused(load_bytes("both.lilivy", join(both)), file("both.lilivy"), edits[1].second);
    Parts table = parts;
    table.manifest = replaced(table.manifest, R"("table": 0.56)", R"("table": 0.9)");
    expect_refused(load_bytes("wide.lilivy", join(table)), file("wide.lilivy"),
                   "objects[0]'s gem has proportions outside the ranges its cut holds");
}

TEST_F(Native, KeepsEveryAlloy) {
    Document written;
    for (const core::AlloyFacts& each : core::kAlloys) {
        push(written, Edit::add_object(std::string{each.key}, LayerTable::kDefaultLayer, cube(),
                                       kDeflection, core::Metal{.alloy = each.alloy}));
    }
    const auto path = file("alloys.lilivy");
    ASSERT_TRUE(save_document(path, written).has_value());
    const auto read = load_document(path, kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->model().objects().size(), core::kAlloys.size());
    for (std::size_t index = 0; index < core::kAlloys.size(); ++index) {
        EXPECT_EQ(read->model().objects()[index].role,
                  core::ObjectRole{core::Metal{.alloy = core::kAlloys.at(index).alloy}});
    }
}

TEST_F(Native, RefusesAnUnknownAlloyByName) {
    Parts parts = split(saved_cube());
    parts.manifest = replaced(parts.manifest, R"("metal": null)", R"("metal": "18k-green")");
    expect_refused(
        load_bytes("green.lilivy", join(parts)), file("green.lilivy"),
        R"(the manifest's objects[0].metal is no alloy this version knows: "18k-green")");
}

// "metal" is a key of version 2: a version 1 file does not hold it, and a
// version 2 file must.
TEST_F(Native, KnowsMetalFromVersion2) {
    // A version 2 manifest: the saved one, without version 3's "gem".
    Parts parts = split(saved_cube());
    parts.manifest = replaced(parts.manifest, R"(,
      "gem": null)",
                              "");
    parts.version = 1;
    expect_refused(load_bytes("v1.lilivy", join(parts)), file("v1.lilivy"),
                   R"(the manifest's objects[0] holds a key this version does not know: "metal")");

    parts.version = 2;
    parts.manifest = replaced(parts.manifest, R"(,
      "metal": null)",
                              "");
    expect_refused(load_bytes("v2.lilivy", join(parts)), file("v2.lilivy"),
                   R"(the manifest's objects[0] lacks "metal")");

    parts.version = 1;
    const auto read = load_bytes("plain.lilivy", join(parts));
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    ASSERT_EQ(read->model().objects().size(), 1U);
    EXPECT_EQ(read->model().objects()[0].role, core::ObjectRole{core::Plain{}});
}

// "gem" is a key of version 3: a version 2 file does not hold it, and a
// version 3 file must.
TEST_F(Native, KnowsGemFromVersion3) {
    Parts parts = split(saved_cube());
    parts.version = 2;
    expect_refused(load_bytes("v2.lilivy", join(parts)), file("v2.lilivy"),
                   R"(the manifest's objects[0] holds a key this version does not know: "gem")");

    parts.version = 3;
    parts.manifest = replaced(parts.manifest, R"(,
      "gem": null)",
                              "");
    expect_refused(load_bytes("v3.lilivy", join(parts)), file("v3.lilivy"),
                   R"(the manifest's objects[0] lacks "gem")");
}

TEST_F(Native, ReadsTheVersion4GoldenFile) {
    const auto read = load_document(golden(4), kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    expect_design(*read, kShankRole, 4);
    expect_gem(*read);
}

// A design saved before the facets of these cuts were laid anew opens, its
// gems on the solids made of them today.
TEST_F(Native, ReadsTheCutsOfAVersion3File) {
    const auto read = load_document(
        std::filesystem::path{LILIVY_TEST_DATA_DIR} / "native" / "v3-cuts.lilivy", kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    expect_cuts(*read, kCutsOfVersion3);
}

// And one saved by version 4. If this fails once the facets of a cut are
// laid otherwise, designs that hold one no longer open: the format needs a
// new version (ADR021).
TEST_F(Native, ReadsTheCutsOfAVersion4File) {
    const auto read = load_document(
        std::filesystem::path{LILIVY_TEST_DATA_DIR} / "native" / "v4-cuts.lilivy", kDeflection);
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    expect_cuts(*read, kCutsOfVersion4);
}

// A solid whose facets are laid a little otherwise than its gem's is one an
// older Lilivy may have made: made again in a file of its version, and
// refused in one of this version. One of another size is refused in both.
TEST_F(Native, MakesAGemOfAnEarlierLayoutAgain) {
    const auto path = file("stone.lilivy");
    const std::array round{core::Cut::RoundBrilliant};
    ASSERT_TRUE(save_document(path, design_of_cuts(round)).has_value());
    Parts parts = split(bytes_of(path));
    const std::string manifest = parts.manifest;
    parts.manifest = replaced(manifest, R"("star": 0.5)", R"("star": 0.55)");
    expect_refused(load_bytes("today.lilivy", join(parts)), file("today.lilivy"),
                   "objects[0]'s shape is not the solid of its gem");
    parts.version = 3;
    const auto read = load_bytes("earlier.lilivy", join(parts));
    ASSERT_TRUE(read.has_value()) << read.error().message.text();
    expect_cuts(*read, round);

    parts.manifest = replaced(manifest, R"("table": 0.56)", R"("table": 0.6)");
    expect_refused(load_bytes("lower.lilivy", join(parts)), file("lower.lilivy"),
                   "objects[0]'s shape is not the solid of its gem");
    for (const auto* const size : {"5.98", "6.02", "3.0"}) {
        parts.manifest = replaced(manifest, "6.0", size);
        expect_refused(load_bytes("size.lilivy", join(parts)), file("size.lilivy"),
                       "objects[0]'s shape is not the solid of its gem");
    }
}

// Writes the golden file of the version this build writes, when that file
// does not exist yet: run it once, when a new format version is made, with
// --gtest_also_run_disabled_tests. A golden file is never rewritten.
TEST_F(Native, DISABLED_WriteTheGoldenFileOfThisVersion) {
    const auto path = golden(kNativeVersion);
    ASSERT_FALSE(std::filesystem::exists(path)) << path << " is kept as it was first written";
    const auto saved = save_document(path, design_with_gem());
    ASSERT_TRUE(saved.has_value()) << saved.error().message.text();
}

// The same for the file of every cut whose facets that version laid anew.
TEST_F(Native, DISABLED_WriteTheCutsOfThisVersion) {
    const auto path = std::filesystem::path{LILIVY_TEST_DATA_DIR} / "native" /
                      std::format("v{}-cuts.lilivy", kNativeVersion);
    ASSERT_FALSE(std::filesystem::exists(path)) << path << " is kept as it was first written";
    const auto saved = save_document(path, design_of_cuts(kCutsOfVersion4));
    ASSERT_TRUE(saved.has_value()) << saved.error().message.text();
}

// A save that is refused leaves the file that was there as it was. One that
// fails while it is written does too: `ReplaceFile`.
TEST_F(Native, ARefusedSaveLeavesTheOldFile) {
    const auto path = file("kept.lilivy");
    ASSERT_TRUE(save_document(path, design()).has_value());
    const std::string before = bytes_of(path);

    Document unsaveable;
    for (std::size_t index = 0; index < kNativeLayerCap; ++index) {
        ASSERT_TRUE(unsaveable.push(Edit::add_layer(std::format("L{}", index), kRuby)));
    }
    ASSERT_FALSE(save_document(path, unsaveable).has_value());
    EXPECT_EQ(bytes_of(path), before);
}

TEST_F(Native, RefusesAFileWithoutTheMagic) {
    std::string bytes = saved_cube();
    bytes[0] = 'X';
    expect_refused(load_bytes("magic.lilivy", bytes), file("magic.lilivy"),
                   "not a Lilivy document");
}

TEST_F(Native, RefusesANewerVersionByNumber) {
    Parts parts = split(saved_cube());
    parts.version = kNativeVersion + 1;
    expect_refused(load_bytes("newer.lilivy", join(parts)), file("newer.lilivy"),
                   std::format("format version {}", kNativeVersion + 1));
}

TEST_F(Native, RefusesATruncatedHeader) {
    const std::string bytes = saved_cube().substr(0, kMagicBytes + kVersionBytes);
    expect_refused(load_bytes("short.lilivy", bytes), file("short.lilivy"), "header is cut short");
}

TEST_F(Native, RefusesAManifestLengthPastTheFile) {
    std::string bytes = saved_cube();
    bytes.replace(kMagicBytes + kVersionBytes, kLengthBytes,
                  little_endian(bytes.size(), kLengthBytes));
    expect_refused(load_bytes("long.lilivy", bytes), file("long.lilivy"),
                   "manifest's length runs past the end of the file");
}

TEST_F(Native, RefusesAShapeLengthPastTheFile) {
    const std::string bytes = saved_cube();
    Parts parts = split(bytes);
    // The table: a count, then the first shape's length.
    parts.shapes.replace(kLengthBytes, kLengthBytes, little_endian(bytes.size(), kLengthBytes));
    expect_refused(load_bytes("blob.lilivy", join(parts)), file("blob.lilivy"),
                   "shape 0's length runs past the end of the file");
}

TEST_F(Native, RefusesInvalidUtf8) {
    Parts parts = split(saved_cube());
    parts.manifest = replaced(parts.manifest, R"("Box")", "\"\xC3\x28\"");
    expect_refused(load_bytes("utf8.lilivy", join(parts)), file("utf8.lilivy"), "UTF-8");
}

// A control character JSON lets through, escaped.
TEST_F(Native, RefusesAControlCharacterInAName) {
    Parts parts = split(saved_cube());
    parts.manifest = replaced(parts.manifest, R"("Box")", R"("Bell\u0007")");
    expect_refused(load_bytes("bell.lilivy", join(parts)), file("bell.lilivy"),
                   "objects[0].name holds a control character");
}

TEST_F(Native, RefusesAnUnknownKeyByName) {
    Parts parts = split(saved_cube());
    parts.manifest =
        replaced(parts.manifest, R"("units": "mm",)", R"("units": "mm", "colour_space": "srgb",)");
    expect_refused(load_bytes("key.lilivy", join(parts)), file("key.lilivy"),
                   R"(a key this version does not know: "colour_space")");
}

TEST_F(Native, RefusesAnInvalidShape) {
    // An edge whose end vertex lies 5 mm off its line.
    TopoDS_Edge edge;
    const BRep_Builder builder;
    const auto line = detail::make_handle<Geom_Line>(gp_Pnt{0.0, 0.0, 0.0}, gp_Dir{1.0, 0.0, 0.0});
    builder.MakeEdge(edge, line, 1e-7);
    TopoDS_Vertex start;
    TopoDS_Vertex end;
    builder.MakeVertex(start, gp_Pnt{0.0, 0.0, 0.0}, 1e-7);
    builder.MakeVertex(end, gp_Pnt{10.0, 5.0, 0.0}, 1e-7);
    builder.Add(edge, start.Oriented(TopAbs_FORWARD));
    builder.Add(edge, end.Oriented(TopAbs_REVERSED));
    builder.Range(edge, 0.0, 10.0);

    Parts parts = split(saved_cube());
    parts.shapes = shape_table(edge);
    expect_refused(load_bytes("invalid.lilivy", join(parts)), file("invalid.lilivy"),
                   "shape 0 is not a valid shape");
}

TEST_F(Native, RefusesAShapeOutOfReach) {
    gp_Trsf far_away;
    far_away.SetTranslation(gp_Vec{2.0 * kImportReach.value(), 0.0, 0.0});
    const TopoDS_Shape placed =
        BRepPrimAPI_MakeBox{10.0, 10.0, 10.0}.Shape().Moved(TopLoc_Location{far_away});

    Parts parts = split(saved_cube());
    parts.shapes = shape_table(placed);
    expect_refused(load_bytes("far.lilivy", join(parts)), file("far.lilivy"),
                   "shape 0 reaches further than");
}

TEST_F(Native, ReadsUpToTheLayerCapAndRefusesMore) {
    const std::string no_shapes = little_endian(0, kLengthBytes);
    const auto at_cap =
        load_bytes("cap.lilivy", join(Parts{.version = kNativeVersion,
                                            .manifest = manifest_of_layers(kNativeLayerCap),
                                            .shapes = no_shapes}));
    ASSERT_TRUE(at_cap.has_value()) << at_cap.error().message.text();
    EXPECT_EQ(at_cap->layers().layers().size(), kNativeLayerCap);

    expect_refused(
        load_bytes("over.lilivy", join(Parts{.version = kNativeVersion,
                                             .manifest = manifest_of_layers(kNativeLayerCap + 1),
                                             .shapes = no_shapes})),
        file("over.lilivy"), std::format("more than {} layers", kNativeLayerCap));
}

TEST_F(Native, RefusesTwoLayersOfOneName) {
    Parts parts{.version = kNativeVersion,
                .manifest = manifest_of_layers(2),
                .shapes = little_endian(0, kLengthBytes)};
    parts.manifest = replaced(parts.manifest, R"("L1")", R"("L0")");
    expect_refused(load_bytes("twins.lilivy", join(parts)), file("twins.lilivy"),
                   "two layers have the same name");
}

TEST_F(Native, RefusesAMissingKey) {
    Parts parts = split(saved_cube());
    parts.manifest = replaced(parts.manifest, R"("app": "Lilivy Jewelry Studio",)", "");
    expect_refused(load_bytes("lacks.lilivy", join(parts)), file("lacks.lilivy"),
                   R"(the manifest lacks "app")");
}

TEST_F(Native, RefusesBytesAfterTheLastShape) {
    expect_refused(load_bytes("tail.lilivy", saved_cube() + "x"), file("tail.lilivy"),
                   "goes on after its last shape");
}

TEST_F(Native, RefusesBytesLeftInsideAShape) {
    Parts parts = split(saved_cube());
    // The table: a count, a length, then the blob, given one byte more.
    const std::string blob = parts.shapes.substr(2 * kLengthBytes) + "x";
    parts.shapes = little_endian(1, kLengthBytes) + little_endian(blob.size(), kLengthBytes) + blob;
    expect_refused(load_bytes("inside.lilivy", join(parts)), file("inside.lilivy"),
                   "shape 0 goes on after its shape ends");
}

// Each object has its own shape: one shape named by many objects would be
// meshed once for each, a cost the file's size does not bound.
TEST_F(Native, RefusesAnObjectNamingAnotherObjectsShape) {
    Document document;
    push(document, Edit::add_object("First", LayerTable::kDefaultLayer, cube(), kDeflection));
    push(document, Edit::add_object("Second", LayerTable::kDefaultLayer, cube(), kDeflection));
    const auto path = file("two.lilivy");
    ASSERT_TRUE(save_document(path, document).has_value());
    Parts parts = split(bytes_of(path));
    parts.manifest = replaced(parts.manifest, R"("shape": 1)", R"("shape": 0)");
    expect_refused(load_bytes("shared.lilivy", join(parts)), file("shared.lilivy"),
                   "objects[1].shape is not 1, its own");
}

// The smallest manifest the reader takes: one layer, no object.
constexpr std::string_view kLayer =
    R"({"name": "L0", "colour": [1, 2, 3], "visible": true, "locked": false})";

std::string manifest_with(std::string_view layers, std::string_view objects) {
    return std::format(R"({{"format": "lilivy", "app": "test", "units": "mm", "layers": [{}], )"
                       R"("current_layer": 0, "objects": [{}]}})",
                       layers, objects);
}

/// A manifest the reader refuses, and a part of why.
struct Malformed {
    std::string_view what;
    std::string manifest;
    std::uint64_t shapes;  // The count the shape table states; no shape follows.
    std::string why;
};

// Each refusal of the manifest's reader, from the JSON up to the indices.
TEST_F(Native, RefusesEachMalformedManifest) {
    const std::string one = manifest_with(kLayer, "");
    const std::string with_object = manifest_with(
        kLayer, R"({"name": "O", "layer": 0, "shape": 0, "metal": null, "gem": null})");
    const std::string with_gem = manifest_with(
        kLayer, R"({"name": "G", "layer": 0, "shape": 0, "metal": null, "gem": {"cut": "round", )"
                R"("material": "diamond", "size": [6.5], "origin": [0, 0, 0], "z": [0, 0, 1], )"
                R"("x": [1, 0, 0], "proportions": {"table": 0.56, "crown_angle": 34.5, )"
                R"("pavilion_angle": 40.75, "girdle": 0.03, "star": 0.5, "lower_half": 0.8, )"
                R"("culet": 0}}})");
    const std::vector<Malformed> cases{
        {"another format", replaced(one, R"("lilivy")", R"("other")"), 0,
         R"(the manifest's format must be "lilivy")"},
        {"other units", replaced(one, R"("mm")", R"("in")"), 0,
         R"(the manifest's units must be "mm")"},
        {"a number for a name", replaced(one, R"("test")", "7"), 0,
         "the manifest's app must be a name"},
        {"a number for a flag", replaced(one, R"("visible": true)", R"("visible": 1)"), 0,
         "the manifest's layers[0].visible must be true or false"},
        {"null for a flag", replaced(one, R"("locked": false)", R"("locked": null)"), 0,
         "the manifest's layers[0].locked must be true or false"},
        {"four channels", replaced(one, "[1, 2, 3]", "[1, 2, 3, 4]"), 0,
         "the manifest's layers[0].colour must be three channels from 0 to 255"},
        {"two channels", replaced(one, "[1, 2, 3]", "[1, 2]"), 0,
         "the manifest's layers[0].colour must be three channels"},
        {"a channel past 255", replaced(one, "[1, 2, 3]", "[1, 2, 256]"), 0,
         "the manifest's layers[0].colour must be three channels"},
        {"a negative channel", replaced(one, "[1, 2, 3]", "[-1, 2, 3]"), 0,
         "the manifest's layers[0].colour must be three channels"},
        {"a colour that is a name", replaced(one, "[1, 2, 3]", R"("red")"), 0,
         "the manifest's layers[0].colour must be three channels"},
        {"a negative index", replaced(one, R"("current_layer": 0)", R"("current_layer": -1)"), 0,
         "the manifest's current_layer must be the index of a layer"},
        {"a fractional index", replaced(one, R"("current_layer": 0)", R"("current_layer": 0.5)"), 0,
         "the manifest's current_layer must be the index of a layer"},
        {"layers that are a name", replaced(one, std::format("[{}]", kLayer), R"("L0")"), 0,
         "the manifest's layers must be an array of layers"},
        {"a key twice", replaced(one, R"("units": "mm",)", R"("units": "mm", "units": "mm",)"), 0,
         R"(the manifest holds "units" twice)"},
        {"a layer that lacks a key", replaced(one, R"(, "locked": false)", ""), 0,
         R"(the manifest's layers[0] lacks "locked")"},
        {"a long unknown key",
         replaced(one, R"("units")", std::format(R"("{}")", std::string(65, 'k'))), 0,
         "a key this version does not know: one not shown"},
        {"an array in the layers", replaced(one, "[{", "[[], {"), 0,
         "each of the manifest's layers must be an object"},
        {"a number in the objects", manifest_with(kLayer, "1"), 0,
         "each of the manifest's objects must be an object"},
        {"an array for a manifest", "[]", 0, "the manifest must be one JSON object"},
        {"a number for a manifest", "7", 0, "the manifest must be one JSON object"},
        {"JSON after the manifest", one + " {}", 0, "the manifest is not valid JSON"},
        {"a manifest cut short", one.substr(0, one.size() - 1), 0,
         "the manifest is not valid JSON"},
        {"an empty layer name", replaced(one, R"("L0")", R"("")"), 0,
         "layers[0] is refused: a layer's name is empty"},
        {"a name past the cap",
         replaced(one, R"("L0")", std::format(R"("{}")", std::string(kNativeNameCap + 1, 'n'))), 0,
         std::format("the manifest's layers[0].name is longer than {} bytes", kNativeNameCap)},
        {"no layer", manifest_with("", ""), 0, "the manifest holds no layer"},
        {"a current layer past the layers",
         replaced(one, R"("current_layer": 0)", R"("current_layer": 1)"), 0,
         "the manifest's current_layer is not the index of a layer"},
        {"more objects than shapes", with_object, 0, "the manifest has 1 objects for 0 shapes"},
        {"more shapes than objects", one, 1, "the manifest has 0 objects for 1 shapes"},
        {"an object on no layer", replaced(with_object, R"("layer": 0)", R"("layer": 1)"), 1,
         "the manifest's objects[0].layer is not the index of a layer"},
        {"a name for a shape", replaced(with_object, R"("shape": 0)", R"("shape": "0")"), 1,
         "the manifest's objects[0].shape must be the index of a shape"},
        {"an alloy in capitals",
         replaced(with_object, R"("metal": null)", R"("metal": "18K-ROSE")"), 1,
         R"(the manifest's objects[0].metal must be written "18k-rose", in lower case)"},
        {"a number for a metal", replaced(with_object, R"("metal": null)", R"("metal": 7)"), 1,
         "the manifest's objects[0].metal must be null or the name of an alloy"},
        {"an alloy past the shown cap",
         replaced(with_object, R"("metal": null)",
                  std::format(R"("metal": "{}")", std::string(65, 'k'))),
         1, "the manifest's objects[0].metal is no alloy this version knows: one not shown"},
        {"a number for a gem", replaced(with_object, R"("gem": null)", R"("gem": 7)"), 1,
         "the manifest's objects[0].gem must be null or a gem"},
        {"an array for a gem", replaced(with_object, R"("gem": null)", R"("gem": [])"), 1,
         "the manifest's objects[0].gem must be null or a gem"},
        {"a gem that lacks a key", replaced(with_gem, R"("material": "diamond", )", ""), 1,
         R"(the manifest's objects[0].gem lacks "material")"},
        {"an unknown key in a gem",
         replaced(with_gem, R"("cut": "round")", R"("cut": "round", "carat": 1)"), 1,
         R"(the manifest's objects[0].gem holds a key this version does not know: "carat")"},
        {"a number for a cut", replaced(with_gem, R"("cut": "round")", R"("cut": 1)"), 1,
         "the manifest's objects[0].gem.cut must be the name of a cut"},
        {"a size of no number", replaced(with_gem, "[6.5]", "[]"), 1,
         "the manifest's objects[0].gem.size must be one or two numbers"},
        {"a size of three numbers", replaced(with_gem, "[6.5]", "[6.5, 6.5, 6.5]"), 1,
         "the manifest's objects[0].gem.size must be one or two numbers"},
        {"a size that is a name", replaced(with_gem, "[6.5]", R"(["6.5"])"), 1,
         "the manifest's objects[0].gem.size must be one or two numbers"},
        {"an origin of two numbers", replaced(with_gem, "[0, 0, 0]", "[0, 0]"), 1,
         "the manifest's objects[0].gem.origin must be three numbers"},
        {"an axis of four numbers", replaced(with_gem, "[0, 0, 1]", "[0, 0, 1, 0]"), 1,
         "the manifest's objects[0].gem.z must be three numbers"},
        {"proportions that are a number",
         replaced(with_gem, R"("proportions": {)", R"("proportions": 1, "p": {)"), 1,
         "the manifest's objects[0].gem.proportions must be an object of seven numbers"},
        {"proportions that lack a key", replaced(with_gem, R"(, "culet": 0)", ""), 1,
         R"(the manifest's objects[0].gem.proportions lacks "culet")"},
        {"a name for a proportion", replaced(with_gem, R"("star": 0.5)", R"("star": "half")"), 1,
         "the manifest's objects[0].gem.proportions.star must be a number"},
        {"a proportion twice", replaced(with_gem, R"("star": 0.5)", R"("star": 0.5, "star": 0.5)"),
         1, R"(the manifest's objects[0].gem.proportions holds "star" twice)"},
        {"a gem nested in a gem", replaced(with_gem, R"("x": [1, 0, 0])", R"("x": {"cut": 1})"), 1,
         "the manifest's objects[0].gem.x must be three numbers"},
        {"an unknown key in an object",
         replaced(with_object, R"("shape": 0)", R"("shape": 0, "mass": 1)"), 1,
         R"(the manifest's objects[0] holds a key this version does not know: "mass")"},
    };
    for (const Malformed& malformed : cases) {
        SCOPED_TRACE(malformed.what);
        const auto read = load_bytes(
            "bad.lilivy", join(Parts{.version = kNativeVersion,
                                     .manifest = malformed.manifest,
                                     .shapes = little_endian(malformed.shapes, kLengthBytes)}));
        expect_refused(read, file("bad.lilivy"), malformed.why);
    }
}

// A number too large for any type is quoted whole in the JSON library's
// message: the refusal shows only the start of it.
TEST_F(Native, ShowsOnlyTheStartOfAHugeNumber) {
    const std::string huge(100'000, '9');
    const auto read = load_bytes(
        "huge.lilivy",
        join(Parts{.version = kNativeVersion,
                   .manifest = replaced(manifest_with(kLayer, ""), R"("current_layer": 0)",
                                        std::format(R"("current_layer": {})", huge)),
                   .shapes = little_endian(0, kLengthBytes)}));
    expect_refused(read, file("huge.lilivy"), "the manifest is not valid JSON");
    ASSERT_FALSE(read.has_value());
    EXPECT_LT(read.error().message.text().size(), 300U)
        << read.error().message.text().substr(0, 300);
}

TEST_F(Native, RefusesVersionZero) {
    Parts parts = split(saved_cube());
    parts.version = 0;
    expect_refused(load_bytes("zero.lilivy", join(parts)), file("zero.lilivy"),
                   "format version 0, which does not exist");
}

TEST_F(Native, RefusesAManifestPastItsCap) {
    std::string bytes = saved_cube();
    bytes.replace(kMagicBytes + kVersionBytes, kLengthBytes,
                  little_endian(kNativeManifestCap + 1, kLengthBytes));
    expect_refused(load_bytes("big.lilivy", bytes), file("big.lilivy"),
                   std::format("the manifest is longer than {} bytes", kNativeManifestCap));
}

TEST_F(Native, RefusesMoreShapesThanTheCap) {
    expect_refused(
        load_bytes("shapes.lilivy",
                   join(Parts{.version = kNativeVersion,
                              .manifest = manifest_with(kLayer, ""),
                              .shapes = little_endian(kNativeObjectCap + 1, kLengthBytes)})),
        file("shapes.lilivy"), std::format("the file holds more than {} shapes", kNativeObjectCap));
}

// Version 1, whose objects are short enough that one past the cap still
// fits the manifest's cap; the object cap is the same in every version.
TEST_F(Native, RefusesMoreObjectsThanTheCap) {
    std::string objects;
    for (std::size_t index = 0; index <= kNativeObjectCap; ++index) {
        objects += index == 0 ? R"({"name":"","layer":0,"shape":0})"
                              : R"(,{"name":"","layer":0,"shape":0})";
    }
    expect_refused(
        load_bytes("objects.lilivy", join(Parts{.version = 1,
                                                .manifest = manifest_with(kLayer, objects),
                                                .shapes = little_endian(0, kLengthBytes)})),
        file("objects.lilivy"), std::format("more than {} objects", kNativeObjectCap));
}

// Names within their cap, enough of them to pass the manifest's: what the
// reader would refuse is not written. (The file's own cap, 512 MiB of
// shapes, is checked the same way and not tested: no test writes that much.)
TEST_F(Native, SaveRefusesAManifestPastItsCap) {
    Document document;
    const Shape line =
        made(make_line(Point3{.x = 0.0, .y = 0.0, .z = 0.0}, Point3{.x = 1.0, .y = 0.0, .z = 0.0}));
    const std::string name(kNativeNameCap, 'n');
    for (std::size_t index = 0; index <= kNativeManifestCap / kNativeNameCap; ++index) {
        push(document, Edit::add_object(name, LayerTable::kDefaultLayer, line, kDeflection));
    }
    const auto path = file("long.lilivy");
    const auto saved = save_document(path, document);
    ASSERT_FALSE(saved.has_value());
    EXPECT_EQ(saved.error().kind, GeometryErrorKind::InvalidArgument);
    EXPECT_NE(saved.error().message.text().find("the manifest would be longer than"),
              std::string::npos)
        << saved.error().message.text();
    EXPECT_FALSE(std::filesystem::exists(path));
}

TEST_F(Native, SaysAFolderIsNotAFile) {
    const auto folder = file("folder.lilivy");
    std::filesystem::create_directory(folder);
    expect_refused(load_document(folder, kDeflection), folder, "it is not a file");
}

}  // namespace
}  // namespace lilivy::geometry
