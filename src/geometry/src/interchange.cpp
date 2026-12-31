// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/interchange.hpp"

#include <BRepBuilderAPI_Transform.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Builder.hxx>
#include <DESTEP_Parameters.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <NCollection_HSequence.hxx>
#include <NCollection_Map.hxx>
#include <NCollection_Sequence.hxx>
#include <Quantity_Color.hxx>
#include <Quantity_TypeOfColor.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <STEPConstruct_ExternRefs.hxx>
#include <STEPControl_Reader.hxx>
#include <Standard_Handle.hxx>
#include <StlAPI_Writer.hxx>
#include <TCollection_AsciiString.hxx>
#include <TCollection_ExtendedString.hxx>
#include <TDF_AttributeIterator.hxx>
#include <TDF_Label.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shape.hxx>
#include <UnitsMethods_LengthUnit.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_ColorType.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_LayerTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <ios>
#include <istream>
#include <iterator>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "colour_channel.hpp"
#include "errors.hpp"
#include "file_errors.hpp"
#include "guarded.hpp"
#include "import_check.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/name.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/mesh_import.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "make_handle.hpp"
#include "progress.hpp"
#include "replace_file.hpp"
#include "shape_access.hpp"
#include "step_placements.hpp"
#include "validate.hpp"

namespace lilivy::geometry {

namespace {

/// The layer of an object whose file sets none: the name of the layer every
/// new document starts with (`core::LayerTable`).
constexpr const char* kDefaultLayerName = "Default";

/// The most bytes an ASCII STL file may hold, `kStlTriangleCap` triangles
/// of this many bytes each: OpenCASCADE's own writer takes about 315 a
/// facet, every number in scientific notation.
constexpr std::uintmax_t kAsciiBytesPerTriangle = 512;

/// A binary STL file: an 80-byte header, a 4-byte triangle count, then 50
/// bytes per triangle.
constexpr std::uintmax_t kBinaryHeaderBytes = 80;
constexpr std::uintmax_t kBinaryCountBytes = 4;
constexpr std::uintmax_t kBinaryTriangleBytes = 50;

constexpr double kChannelMax = 255.0;

using detail::file_error;
using detail::readable_size;
using detail::utf8;

std::string to_utf8(const TCollection_ExtendedString& text) {
    // With no replacement character, the conversion gives UTF-8.
    const TCollection_AsciiString converted{text};
    return std::string{converted.ToCString(), static_cast<std::size_t>(converted.Length())};
}

TCollection_ExtendedString from_utf8(const std::string& text) {
    return TCollection_ExtendedString{text.c_str(), true};
}

core::Rgb to_rgb(const Quantity_Color& colour) {
    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
    colour.Values(red, green, blue, Quantity_TOC_sRGB);
    return core::Rgb{.red = detail::colour_channel(red),
                     .green = detail::colour_channel(green),
                     .blue = detail::colour_channel(blue)};
}

Quantity_Color to_quantity(const core::Rgb& colour) {
    return Quantity_Color{colour.red / kChannelMax, colour.green / kChannelMax,
                          colour.blue / kChannelMax, Quantity_TOC_sRGB};
}

/// An XCAF document in millimetres, for the life of this object.
///
/// Made without `XCAFApp_Application`, which a document needs only to be
/// saved in OpenCASCADE's own formats: the application's first use builds a
/// table of presentation drivers that is never freed. And taken apart when it
/// goes: the layer tool links a layer and its shapes through nodes that hold
/// each other by handle, a cycle that releasing the document would leak;
/// forgetting every attribute unlinks them first.
class XcafDocument final {
public:
    XcafDocument()
        : document_{
              detail::make_handle<TDocStd_Document>(TCollection_ExtendedString{"MDTV-XCAF"})} {
        XCAFDoc_DocumentTool::Set(document_->Main(), false);
        XCAFDoc_DocumentTool::SetLengthUnit(document_, 1.0, UnitsMethods_LengthUnit_Millimeter);
        shapes_ = XCAFDoc_DocumentTool::ShapeTool(document_->Main());
        colours_ = XCAFDoc_DocumentTool::ColorTool(document_->Main());
        layers_ = XCAFDoc_DocumentTool::LayerTool(document_->Main());
    }

    ~XcafDocument() {
        try {
            document_->Main().Root().ForgetAllAttributes(true);
        } catch (...) {  // NOLINT(bugprone-empty-catch): a destructor reports nothing.
        }
    }

    XcafDocument(const XcafDocument&) = delete;
    XcafDocument& operator=(const XcafDocument&) = delete;
    XcafDocument(XcafDocument&&) = delete;
    XcafDocument& operator=(XcafDocument&&) = delete;

    [[nodiscard]] const opencascade::handle<TDocStd_Document>& get() const noexcept {
        return document_;
    }

    // The tools, kept for the document's life and lent, not copied: clang's
    // analyzer cannot follow a handle's count through an import, and
    // reports a release in `Standard_Transient` that never happens.
    [[nodiscard]] XCAFDoc_ShapeTool& shapes() const noexcept { return *shapes_; }
    [[nodiscard]] XCAFDoc_ColorTool& colours() const noexcept { return *colours_; }
    [[nodiscard]] XCAFDoc_LayerTool& layers() const noexcept { return *layers_; }

private:
    opencascade::handle<TDocStd_Document> document_;
    opencascade::handle<XCAFDoc_ShapeTool> shapes_;
    opencascade::handle<XCAFDoc_ColorTool> colours_;
    opencascade::handle<XCAFDoc_LayerTool> layers_;
};

/// The name `label` carries, if any. Read in place, through the label's
/// attributes, rather than into a handle: clang's analyzer cannot follow a
/// handle's count this deep in an import, and reports a release in
/// `Standard_Transient` that never happens.
std::optional<std::string> name_of(const TDF_Label& label) {
    for (TDF_AttributeIterator each{label}; each.More(); each.Next()) {
        if (const auto* name = dynamic_cast<const TDataStd_Name*>(each.PtrValue())) {
            std::string text = core::clean_name(to_utf8(name->Get()));
            return text.empty() ? std::nullopt : std::optional{std::move(text)};
        }
    }
    return std::nullopt;
}

/// The first layer set on `label`, if any.
std::optional<std::string> layer_of(XCAFDoc_LayerTool& layers, const TDF_Label& label) {
    NCollection_Sequence<TDF_Label> found;
    TCollection_ExtendedString name;
    if (!layers.GetLayers(label, found) || found.IsEmpty() ||
        !layers.GetLayer(found.First(), name)) {
        return std::nullopt;
    }
    std::string text = to_utf8(name);
    return text.empty() ? std::nullopt : std::optional{std::move(text)};
}

/// The surface colour set on `label`, else its general colour, if any.
std::optional<core::Rgb> colour_of(const TDF_Label& label) {
    for (const XCAFDoc_ColorType type : {XCAFDoc_ColorSurf, XCAFDoc_ColorGen}) {
        Quantity_Color colour;
        if (XCAFDoc_ColorTool::GetColor(label, type, colour)) {
            return to_rgb(colour);
        }
    }
    return std::nullopt;
}

/// A shape of the file's tree, still to visit: a top shape or an assembly's
/// component, with where the assemblies above it put it.
struct Pending {
    TDF_Label label;
    TopLoc_Location placement;
};

/// An object found in the file, before an unnamed one is given a name.
struct Found {
    std::optional<std::string> name;
    std::string layer;
    core::Rgb colour;
    TopoDS_Shape shape;
};

/// What `read` finds on `part`, else on the first of its sub-shapes that has
/// one: the reader puts a style or a layer on a part's solid, or on a face,
/// as often as on the part.
template <typename Read>
auto on_part(const TDF_Label& part, const Read& read) -> decltype(read(part)) {
    if (auto found = read(part)) {
        return found;
    }
    NCollection_Sequence<TDF_Label> subshapes;
    XCAFDoc_ShapeTool::GetSubShapes(part, subshapes);
    for (int index = 1; index <= subshapes.Length(); ++index) {
        if (auto found = read(subshapes.Value(index))) {
            return found;
        }
    }
    return std::nullopt;
}

/// What the file says of one part: `label` is where it is placed (an
/// assembly's component, or a top shape), `part` the part itself.
Found describe(const XcafDocument& document, const TDF_Label& label, const TDF_Label& part,
               TopoDS_Shape shape) {
    XCAFDoc_LayerTool& layers = document.layers();
    const auto layer_on = [&layers](const TDF_Label& on) { return layer_of(layers, on); };
    Found found{.name = name_of(label).or_else([&part] { return name_of(part); }),
                .layer = layer_on(label)
                             .or_else([&] { return on_part(part, layer_on); })
                             .value_or(kDefaultLayerName),
                .colour = kImportedColour,
                .shape = std::move(shape)};
    const auto colour = colour_of(label).or_else([&part] { return on_part(part, &colour_of); });
    if (colour) {
        found.colour = *colour;
    } else if (TDF_Label layer; layers.FindLayer(from_utf8(found.layer), layer)) {
        found.colour = colour_of(layer).value_or(kImportedColour);
    }
    // Cleaned once its colour is found, under the name the file gives it.
    found.layer = core::clean_name(found.layer);
    if (found.layer.empty()) {
        found.layer = kDefaultLayerName;
    }
    return found;
}

/// Every part of the document's tree, in the file's order, each placed where
/// the assemblies above it put it. An explicit stack rather than recursion:
/// a file decides how deep its assemblies nest. Stops at one more than
/// `kStepInstanceCap`, which is refused.
std::vector<Found> flatten(const XcafDocument& document) {
    NCollection_Sequence<TDF_Label> tops;
    document.shapes().GetFreeShapes(tops);
    std::vector<Pending> pending;
    // Pushed last first, so that the first is visited first. The kernel counts from 1.
    for (int index = tops.Length(); index >= 1; --index) {
        pending.push_back(Pending{.label = tops.Value(index), .placement = TopLoc_Location{}});
    }

    std::vector<Found> found;
    while (!pending.empty() && found.size() <= kStepInstanceCap) {
        const Pending next = pending.back();
        pending.pop_back();
        TDF_Label part = next.label;
        TopLoc_Location placement = next.placement;
        if (XCAFDoc_ShapeTool::IsReference(next.label)) {
            if (!XCAFDoc_ShapeTool::GetReferredShape(next.label, part)) {
                continue;
            }
            placement = placement * XCAFDoc_ShapeTool::GetLocation(next.label);
        }
        if (XCAFDoc_ShapeTool::IsAssembly(part)) {
            NCollection_Sequence<TDF_Label> components;
            XCAFDoc_ShapeTool::GetComponents(part, components, false);
            for (int index = components.Length(); index >= 1; --index) {
                pending.push_back(
                    Pending{.label = components.Value(index), .placement = placement});
            }
            continue;
        }
        const TopoDS_Shape shape = XCAFDoc_ShapeTool::GetShape(part);
        if (shape.IsNull()) {
            continue;
        }
        found.push_back(describe(document, next.label, part, shape.Moved(placement)));
    }
    return found;
}

// STL is read here rather than with OpenCASCADE's `RWStl`: its reader merges
// coincident nodes through `Poly_MergeNodesTool`, whose map never frees its
// buckets (OpenCASCADE 8.0.1), so every read leaked, megabytes for an ASCII
// file. Welding merges the corners within the modeling tolerance anyway.

/// A triangle of an STL file: its three corners, in the file's order.
using Triangle = std::array<gp_Pnt, 3>;

constexpr std::size_t kFloatBytes = 4;
constexpr unsigned kBitsPerByte = 8;

/// The first four of `bytes` as an unsigned little-endian number: how a
/// binary STL file stores its count and, bit for bit, its floats.
std::uint32_t little_endian(std::span<const char> bytes) {
    const auto number = bytes.first(kFloatBytes);
    return std::accumulate(number.rbegin(), number.rend(), std::uint32_t{0},
                           [](std::uint32_t value, char byte) {
                               return (value << kBitsPerByte) | static_cast<unsigned char>(byte);
                           });
}

std::unexpected<GeometryError> over_cap(const std::filesystem::path& path) {
    return file_error(path, GeometryErrorKind::InvalidArgument,
                      core::marked("Message",
                                   "the file has more than %1 triangles, the most an STL import "
                                   "takes"),
                      kStlTriangleCap);
}

/// The corner at `xyz`, or why the file at `path` cannot have it: a corner
/// must be finite and within `kImportReach` of 0 on every axis.
std::expected<gp_Pnt, GeometryError> corner_at(const std::filesystem::path& path,
                                               const std::array<double, 3>& xyz) {
    const auto within = [](double coordinate) {
        return std::isfinite(coordinate) && std::abs(coordinate) <= kImportReach.value();
    };
    if (!std::ranges::all_of(xyz, within)) {
        return file_error(
            path, GeometryErrorKind::InvalidArgument,
            core::marked("Message", "a corner is not finite, or is further than %1 mm from 0"),
            kImportReach.value());
    }
    return gp_Pnt{xyz[0], xyz[1], xyz[2]};
}

/// The triangle count a binary STL file of `size` bytes states, if its
/// header states one that its size bears out; else nothing (ASCII).
std::optional<std::uintmax_t> binary_count(const std::filesystem::path& path, std::uintmax_t size) {
    if (size < kBinaryHeaderBytes + kBinaryCountBytes) {
        return std::nullopt;
    }
    std::ifstream file{path, std::ios::binary};
    std::array<char, kBinaryCountBytes> bytes{};
    file.seekg(static_cast<std::streamoff>(kBinaryHeaderBytes));
    if (!file.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) {
        return std::nullopt;
    }
    const std::uintmax_t count = little_endian(bytes);
    if (size != kBinaryHeaderBytes + kBinaryCountBytes + (count * kBinaryTriangleBytes)) {
        return std::nullopt;
    }
    return count;
}

/// The `count` triangles of the binary STL file at `path`. Each is a record
/// of a normal, which is not read, three corners, three floats each, and two
/// bytes of attributes.
std::expected<std::vector<Triangle>, GeometryError> read_binary(const std::filesystem::path& path,
                                                                std::uintmax_t count) {
    std::ifstream file{path, std::ios::binary};
    file.seekg(static_cast<std::streamoff>(kBinaryHeaderBytes + kBinaryCountBytes));
    std::vector<Triangle> triangles;
    triangles.reserve(static_cast<std::size_t>(count));
    std::array<char, kBinaryTriangleBytes> record{};
    for (std::uintmax_t index = 0; index < count; ++index) {
        if (!file.read(record.data(), static_cast<std::streamsize>(record.size()))) {
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "the file is cut short"));
        }
        Triangle triangle;
        for (std::size_t corner = 0; corner < triangle.size(); ++corner) {
            std::array<double, 3> xyz{};
            for (std::size_t axis = 0; axis < xyz.size(); ++axis) {
                // Past the normal's three floats.
                const std::size_t offset = kFloatBytes * (3 + (corner * 3) + axis);
                const auto bits = little_endian(std::span{record}.subspan(offset, kFloatBytes));
                xyz.at(axis) = static_cast<double>(std::bit_cast<float>(bits));
            }
            const auto point = corner_at(path, xyz);
            if (!point) {
                return std::unexpected{point.error()};
            }
            triangle.at(corner) = *point;
        }
        triangles.push_back(triangle);
    }
    return triangles;
}

/// Whether `word` is `keyword`, a lower-case word, in any case: STL files
/// write their keywords in either.
bool is_keyword(std::string_view word, std::string_view keyword) {
    return std::ranges::equal(word, keyword, [](char typed, char wanted) {
        return std::tolower(static_cast<unsigned char>(typed)) == wanted;
    });
}

/// `text` as a number, if it is one and nothing else; a leading `+`, which
/// `from_chars` does not take, is allowed.
std::optional<double> number_of(std::string_view text) {
    // `from_chars` takes a `-` but not a `+`; after a `+`, no second sign.
    if (text.starts_with('+')) {
        text.remove_prefix(1);
        if (text.starts_with('-')) {
            return std::nullopt;
        }
    }
    double value = 0.0;
    const char* const end = std::to_address(text.end());
    const auto [rest, error] = std::from_chars(std::to_address(text.begin()), end, value);
    if (error != std::errc{} || rest != end) {
        return std::nullopt;
    }
    return value;
}

/// The triangles of the ASCII STL file at `path`: every three `vertex`
/// lines make one, and the words between them are not read. At most
/// `kStlTriangleCap`.
std::expected<std::vector<Triangle>, GeometryError> read_ascii(const std::filesystem::path& path) {
    std::ifstream file{path};
    std::string word;
    if (!(file >> word) || !is_keyword(word, "solid")) {
        return file_error(path, GeometryErrorKind::InvalidArgument,
                          core::marked("Message", "the file is not STL"));
    }
    std::vector<Triangle> triangles;
    Triangle triangle;
    std::size_t corners = 0;
    while (file >> word) {
        if (!is_keyword(word, "vertex")) {
            continue;
        }
        std::array<double, 3> xyz{};
        for (double& coordinate : xyz) {
            const auto number = (file >> word) ? number_of(word) : std::nullopt;
            if (!number) {
                return file_error(path, GeometryErrorKind::InvalidArgument,
                                  core::marked("Message", "a vertex does not have three numbers"));
            }
            coordinate = *number;
        }
        const auto point = corner_at(path, xyz);
        if (!point) {
            return std::unexpected{point.error()};
        }
        triangle.at(corners % triangle.size()) = *point;
        ++corners;
        if (corners % triangle.size() == 0) {
            if (triangles.size() == kStlTriangleCap) {
                return over_cap(path);
            }
            triangles.push_back(triangle);
        }
    }
    if (corners % triangle.size() != 0) {
        return file_error(path, GeometryErrorKind::InvalidArgument,
                          core::marked("Message", "a facet does not have three vertices"));
    }
    return triangles;
}

/// `triangles` as a mesh, three positions of its own for each: welding
/// joins those that meet (`shape_from_mesh`).
core::Mesh mesh_of(std::span<const Triangle> triangles) {
    core::Mesh mesh;
    mesh.positions.reserve(triangles.size() * 3);
    mesh.triangles.reserve(triangles.size());
    for (const Triangle& triangle : triangles) {
        const auto first = static_cast<std::uint32_t>(mesh.positions.size());
        for (const gp_Pnt& corner : triangle) {
            mesh.positions.push_back(
                core::Point3{.x = corner.X(), .y = corner.Y(), .z = corner.Z()});
        }
        mesh.triangles.push_back({first, first + 1, first + 2});
    }
    return mesh;
}

/// The file at `path`, opened at its first byte after any UTF-8 byte-order
/// mark (which some Windows tools write, and the kernel's parser refuses),
/// if it starts as a STEP file must after that and any white space: with
/// `ISO-10303-21` (ISO 10303-21). Checked before the kernel's parser reads
/// it, which on a file it cannot parse leaks a page of its error log
/// (OpenCASCADE 8.0.1): a file that is not STEP at all never reaches it.
std::optional<std::ifstream> open_step(const std::filesystem::path& path) {
    constexpr std::string_view kKeyword = "ISO-10303-21";
    constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
    std::ifstream file{path, std::ios::binary};
    std::array<char, kByteOrderMark.size()> mark{};
    std::streamoff begin = 0;
    if (file.read(mark.data(), static_cast<std::streamsize>(mark.size())) &&
        std::string_view{mark.data(), mark.size()} == kByteOrderMark) {
        begin = static_cast<std::streamoff>(mark.size());
    }
    file.clear();
    file.seekg(begin);
    file >> std::ws;
    std::array<char, kKeyword.size()> start{};
    file.read(start.data(), static_cast<std::streamsize>(start.size()));
    if (!file || std::string_view{start.data(), start.size()} != kKeyword) {
        return std::nullopt;
    }
    file.seekg(begin);
    return file;
}

/// Refuses part `index` of the file at `path`, named `name`, as
/// `import_refusal` refuses a shape read from a file.
std::expected<void, GeometryError> check_part(const std::filesystem::path& path,
                                              const TopoDS_Shape& shape, std::size_t index,
                                              const std::string& name) {
    if (const auto why = detail::import_refusal(shape)) {
        return file_error(path, GeometryErrorKind::InvalidArgument,
                          core::marked("Message", "part %1 (%2) %3"), index + 1, name, *why);
    }
    return {};
}

/// Making the shapes of a STEP file is one half of an import's progress,
/// checking them the other.
constexpr std::size_t kHalves = 2;

std::unexpected<GeometryError> cancelled(const std::filesystem::path& path) {
    return detail::fail(GeometryErrorKind::Cancelled,
                        core::marked("Message", "the import of %1 was cancelled"),
                        detail::shown_name(path));
}

/// What `import_step` gives of `found`, the parts of the file at `path`: each
/// named, and checked (`check_part`), with `interrupt` polled before it.
std::expected<std::vector<ImportedObject>, GeometryError> checked(const std::filesystem::path& path,
                                                                  std::vector<Found> found,
                                                                  const Interrupt& interrupt) {
    const std::string stem = core::clean_name(utf8(path.stem()));
    std::vector<ImportedObject> objects;
    objects.reserve(found.size());
    for (std::size_t index = 0; index < found.size(); ++index) {
        if (interrupt.stopped()) {
            return cancelled(path);
        }
        interrupt.stage(found.size() + index, kHalves * found.size());
        Found& each = found[index];
        std::string name = std::move(each.name).value_or(
            found.size() == 1 ? stem : std::format("{} {}", stem, index + 1));
        if (auto refused = check_part(path, each.shape, index, name); !refused) {
            return std::unexpected{std::move(refused).error()};
        }
        objects.push_back(ImportedObject{.name = std::move(name),
                                         .layer = std::move(each.layer),
                                         .colour = each.colour,
                                         .shape = detail::ShapeAccess::wrap(each.shape)});
    }
    return objects;
}

/// Makes the shapes of the file `reader` has parsed, which it keeps, and takes
/// what they come to out of `budget`: false if that is more than it has. The
/// kernel polls `interrupt`, and reports to it; stopped, nothing is counted.
bool shapes_within(STEPControl_Reader& reader, detail::ExpansionBudget& budget,
                   const Interrupt& interrupt) {
    detail::Progress progress{interrupt};
    reader.TransferRoots(progress.start());
    for (int index = 1; index <= reader.NbShapes() && !interrupt.stopped(); ++index) {
        const TopoDS_Shape shape = reader.Shape(index);
        // The assemblies' levels, and those of the shape each ends in.
        if (!shape.IsNull() && !budget.take(shape, kStepNestingCap + detail::kShapeNestingCap)) {
            return false;
        }
    }
    return true;
}

/// Fills `document` with the parts of the file at `path`, of `size` bytes,
/// which `reader` has parsed: refused if it places too many, or if they come
/// to too much.
std::expected<void, GeometryError> fill(const XcafDocument& document,
                                        const std::filesystem::path& path, std::uintmax_t size,
                                        STEPCAFControl_Reader& reader, const Interrupt& interrupt) {
    if (const auto why = detail::placement_refusal(reader)) {
        return file_error(path, GeometryErrorKind::InvalidArgument, *why);
    }
    interrupt.stage(0, kHalves);
    // The kernel makes each shape once, however often the file places it, and
    // walks every place of it only as it fills the document: what that comes
    // to is counted between the two.
    detail::ExpansionBudget budget{size};
    const bool within = shapes_within(reader.ChangeReader(), budget, interrupt);
    if (interrupt.stopped()) {
        return cancelled(path);
    }
    if (!within) {
        return file_error(
            path, GeometryErrorKind::InvalidArgument,
            core::marked("Message", "its parts come to more than an import can hold"));
    }
    if (!reader.Transfer(document.get())) {
        return file_error(path, GeometryErrorKind::KernelFailure,
                          core::marked("Message", "the shapes in the file could not be read"));
    }
    return {};
}

using ShapeSet = NCollection_Map<TopoDS_Shape, TopTools_ShapeMapHasher>;

/// `shape` as the STEP writer keeps it apart from every other object: its
/// placement moved into its geometry, and copied if an object before it, in
/// `written`, has the same shape wherever placed. XCAF keeps a placed shape
/// as an assembly of one part, which loses the layer set on it, and the
/// writer makes one product of two objects of one shape, which loses one.
TopoDS_Shape standalone(const TopoDS_Shape& shape, ShapeSet& written) {
    const TopoDS_Shape unplaced = shape.Located(TopLoc_Location{});
    const bool repeated = !written.Add(unplaced);
    if (!repeated && shape.Location().IsIdentity()) {
        return shape;
    }
    BRepBuilderAPI_Transform placed{unplaced, shape.Location().Transformation(), true};
    return placed.Shape();
}

}  // namespace

std::expected<std::vector<ImportedObject>, GeometryError> import_step(
    const std::filesystem::path& path) noexcept {
    return import_step(path, Interrupt::never());
}

std::expected<std::vector<ImportedObject>, GeometryError> import_step(
    const std::filesystem::path& path, const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<std::vector<ImportedObject>, GeometryError> {
        const auto size = readable_size(path);
        if (!size) {
            return std::unexpected{size.error()};
        }
        constexpr std::uintmax_t kMebibyte = std::uintmax_t{1024} * 1024;
        if (*size > kStepFileCap) {
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              core::marked("Message",
                                           "the file is larger than %1 MiB, the most a STEP "
                                           "import reads"),
                              kStepFileCap / kMebibyte);
        }
        auto file = open_step(path);
        if (!file) {
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "the file is not STEP"));
        }
        STEPCAFControl_Reader reader;
        reader.SetNameMode(true);
        reader.SetColorMode(true);
        reader.SetLayerMode(true);
        if (reader.ReadStream(utf8(path).c_str(), *file) != IFSelect_RetDone) {
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "the file is not STEP, or is damaged"));
        }
        // A part kept in another file is read by the kernel from any path
        // the file names, a network share included, before any of our
        // checks: so a file that refers to another is refused, unopened.
        STEPConstruct_ExternRefs references{reader.ChangeReader().WS()};
        references.LoadExternRefs();
        if (references.NbExternRefs() > 0) {
            return file_error(
                path, GeometryErrorKind::InvalidArgument,
                core::marked("Message", "the file refers to other files, which are not read"));
        }
        const XcafDocument document;
        if (auto filled = fill(document, path, *size, reader, interrupt); !filled) {
            return std::unexpected{std::move(filled).error()};
        }
        std::vector<Found> found = flatten(document);
        if (found.empty()) {
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "the file holds no shape"));
        }
        if (found.size() > kStepInstanceCap) {
            return file_error(path, GeometryErrorKind::InvalidArgument, detail::too_many_placed());
        }
        return checked(path, std::move(found), interrupt);
    });
}

std::expected<void, GeometryError> export_step(const std::filesystem::path& path,
                                               std::span<const ExportObject> objects) noexcept {
    return detail::guarded([&]() -> std::expected<void, GeometryError> {
        if (objects.empty()) {
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "nothing to write"));
        }
        const XcafDocument document;
        XCAFDoc_ShapeTool& shapes = document.shapes();
        const XCAFDoc_ColorTool& colours = document.colours();
        const XCAFDoc_LayerTool& layers = document.layers();
        ShapeSet written;
        for (const ExportObject& object : objects) {
            const TDF_Label label = shapes.AddShape(
                standalone(detail::ShapeAccess::occt(object.shape), written), false);
            TDataStd_Name::Set(label, from_utf8(object.name));
            colours.SetColor(label, to_quantity(object.colour), XCAFDoc_ColorSurf);
            layers.SetLayer(label, from_utf8(object.layer));
        }
        STEPCAFControl_Writer writer;
        writer.SetNameMode(true);
        writer.SetColorMode(true);
        writer.SetLayerMode(true);
        DESTEP_Parameters parameters;
        parameters.WriteSchema = DESTEP_Parameters::WriteMode_StepSchema_AP214IS;
        parameters.WriteUnit = UnitsMethods_LengthUnit_Millimeter;
        if (!writer.Transfer(document.get(), parameters)) {
            return file_error(path, GeometryErrorKind::KernelFailure,
                              core::marked("Message", "the shapes could not be put in STEP form"));
        }
        return detail::replace_file(path, [&writer](const std::filesystem::path& name) {
            return writer.Write(utf8(name).c_str()) == IFSelect_RetDone;
        });
    });
}

std::expected<void, GeometryError> export_stl(const std::filesystem::path& path,
                                              std::span<const Shape> shapes,
                                              core::Millimetres deflection, bool binary) noexcept {
    return detail::guarded([&]() -> std::expected<void, GeometryError> {
        if (auto checked = detail::check_deflection(deflection); !checked) {
            return std::unexpected{std::move(checked).error()};
        }
        TopoDS_Compound faces;
        const BRep_Builder builder;
        builder.MakeCompound(faces);
        bool any = false;
        for (const Shape& shape : shapes) {
            const TopoDS_Shape& occt = detail::ShapeAccess::occt(shape);
            if (TopExp_Explorer{occt, TopAbs_FACE}.More()) {
                builder.Add(faces, occt);
                any = true;
            }
        }
        if (!any) {
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "nothing to write: no shape has a face"));
        }
        const BRepMesh_IncrementalMesh mesher{faces, deflection.value()};
        if (!mesher.IsDone()) {
            return file_error(path, GeometryErrorKind::KernelFailure,
                              core::marked("Message", "meshing failed"));
        }
        StlAPI_Writer writer;
        writer.ASCIIMode() = !binary;
        return detail::replace_file(path, [&](const std::filesystem::path& name) {
            return writer.Write(faces, utf8(name).c_str());
        });
    });
}

std::expected<Shape, GeometryError> import_stl(const std::filesystem::path& path) noexcept {
    auto read = import_stl(path, Interrupt::never());
    if (!read) {
        return std::unexpected{std::move(read).error()};
    }
    return std::move(read->shape);
}

std::expected<MeshShape, GeometryError> import_stl(const std::filesystem::path& path,
                                                   const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<MeshShape, GeometryError> {
        const auto size = readable_size(path);
        if (!size) {
            return std::unexpected{size.error()};
        }
        // Refused before the triangles are read, where the size tells.
        std::expected<std::vector<Triangle>, GeometryError> triangles;
        if (const auto count = binary_count(path, *size)) {
            if (*count > kStlTriangleCap) {
                return over_cap(path);
            }
            triangles = read_binary(path, *count);
        } else if (*size > kStlTriangleCap * kAsciiBytesPerTriangle) {
            return over_cap(path);
        } else {
            triangles = read_ascii(path);
        }
        if (!triangles) {
            return std::unexpected{std::move(triangles).error()};
        }
        if (triangles->empty()) {
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              core::marked("Message", "the file holds no triangle"));
        }
        return shape_from_mesh(mesh_of(*triangles),
                               core::Message::verbatim(detail::shown_name(path)),
                               MeshImportOptions{}, interrupt);
    });
}

}  // namespace lilivy::geometry
