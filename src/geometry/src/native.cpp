// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/geometry/native.hpp"

#include <BinTools.hxx>
#include <BinTools_FormatVersion.hxx>
#include <TopoDS_Shape.hxx>

#include <nlohmann/json.hpp>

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
#include <istream>
#include <iterator>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include "edit_access.hpp"
#include "errors.hpp"
#include "guarded.hpp"
#include "import_check.hpp"
#include "lilivy/core/alloy.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/display.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/gem.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "native_reader.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {

namespace {

using core::LayerError;
using core::LayerId;
using core::LayerTable;

// --- The container ----------------------------------------------------------

/// The first bytes of every `.lilivy` file. The Ctrl-Z and the NUL stop a
/// tool that reads the file as text, as PNG's signature does.
constexpr std::array<char, 8> kMagic{'L', 'I', 'L', 'I', 'V', 'Y', '\x1A', '\0'};
constexpr std::size_t kVersionBytes = 4;
constexpr std::size_t kLengthBytes = 8;

/// The binary B-rep form every shape is written in, pinned rather than the
/// kernel's current one, so that a newer OpenCASCADE does not change what a
/// version 1 file holds (ADR021). Version 4 is OpenCASCADE 8.0.1's current.
constexpr BinTools_FormatVersion kShapeFormat = BinTools_FormatVersion_VERSION_4;

constexpr unsigned kBitsPerByte = 8;
constexpr std::uint64_t kByteMask = 0xFF;

/// `value` in `Bytes` bytes, least significant first.
template <std::size_t Bytes>
std::array<char, Bytes> little_endian(std::uint64_t value) noexcept {
    std::array<char, Bytes> bytes{};
    for (char& byte : bytes) {
        byte = static_cast<char>(value & kByteMask);
        value >>= kBitsPerByte;
    }
    return bytes;
}

/// The number `bytes` hold, least significant first.
std::uint64_t from_little_endian(std::span<const char> bytes) noexcept {
    return std::accumulate(bytes.rbegin(), bytes.rend(), std::uint64_t{0},
                           [](std::uint64_t value, char byte) {
                               return (value << kBitsPerByte) | static_cast<unsigned char>(byte);
                           });
}

/// The next `count` bytes of `in`, of which `left` are left, or nothing if
/// fewer are: no length a file states is trusted past its end, so nothing
/// is allocated for more bytes than the file has.
std::optional<std::string> take(std::istream& in, std::uintmax_t& left, std::uintmax_t count) {
    if (count > left) {
        return std::nullopt;
    }
    std::string bytes(static_cast<std::size_t>(count), '\0');
    if (!in.read(bytes.data(), static_cast<std::streamsize>(count))) {
        return std::nullopt;
    }
    left -= count;
    return bytes;
}

/// The next `count` bytes of `in` as a little-endian number, or nothing if
/// fewer are left.
std::optional<std::uint64_t> take_number(std::istream& in, std::uintmax_t& left,
                                         std::size_t count) {
    return take(in, left, count).transform([](const std::string& bytes) {
        return from_little_endian(bytes);
    });
}

// --- Names ------------------------------------------------------------------

constexpr std::uint32_t kFirstPrintable = 0x20;
constexpr std::uint32_t kDelete = 0x7F;
constexpr std::uint32_t kC1End = 0xA0;
constexpr std::uint32_t kBidiEmbeddingFirst = 0x202A;  // LRE, RLE, PDF, LRO, RLO.
constexpr std::uint32_t kBidiEmbeddingLast = 0x202E;
constexpr std::uint32_t kBidiIsolateFirst = 0x2066;  // LRI, RLI, FSI, PDI.
constexpr std::uint32_t kBidiIsolateLast = 0x2069;
constexpr std::uint32_t kSurrogateFirst = 0xD800;
constexpr std::uint32_t kSurrogateLast = 0xDFFF;
constexpr std::uint32_t kLastCodePoint = 0x10FFFF;

/// A UTF-8 lead byte: the mask of its marker bits, the marker, the bits of
/// the code point it carries, the length of its sequence and the smallest
/// code point a sequence that long holds (a smaller one is an overlong
/// form, which RFC 3629 forbids).
struct Lead {
    std::uint32_t mask;
    std::uint32_t marker;
    std::uint32_t payload;
    std::size_t length;
    std::uint32_t minimum;
};
constexpr std::array<Lead, 4> kLeads{
    Lead{.mask = 0x80, .marker = 0x00, .payload = 0x7F, .length = 1, .minimum = 0},
    Lead{.mask = 0xE0, .marker = 0xC0, .payload = 0x1F, .length = 2, .minimum = 0x80},
    Lead{.mask = 0xF0, .marker = 0xE0, .payload = 0x0F, .length = 3, .minimum = 0x800},
    Lead{.mask = 0xF8, .marker = 0xF0, .payload = 0x07, .length = 4, .minimum = 0x10000}};
constexpr std::uint32_t kContinuationMask = 0xC0;
constexpr std::uint32_t kContinuationMarker = 0x80;
constexpr std::uint32_t kContinuationPayload = 0x3F;
constexpr unsigned kContinuationBits = 6;

/// Whether `code` is a control character a name may not hold: C0, DEL, C1,
/// or a bidirectional embedding, override or isolate, which can make a name
/// in a list read as another (#44).
constexpr bool is_control(std::uint32_t code) noexcept {
    return code < kFirstPrintable || (code >= kDelete && code < kC1End) ||
           (code >= kBidiEmbeddingFirst && code <= kBidiEmbeddingLast) ||
           (code >= kBidiIsolateFirst && code <= kBidiIsolateLast);
}

/// The lead `first` is, or null if it is no lead byte.
const Lead* lead_of(std::uint32_t first) noexcept {
    const auto index = static_cast<std::size_t>(std::ranges::distance(
        kLeads.begin(), std::ranges::find_if(kLeads, [first](const Lead& each) {
            return (first & each.mask) == each.marker;
        })));
    return index < kLeads.size() ? &kLeads.at(index) : nullptr;
}

/// Why `text` cannot be a name in a document file, completing a sentence
/// whose subject is the name; nothing if it can be one.
std::optional<std::string> name_refusal(std::string_view text) {
    if (text.size() > kNativeNameCap) {
        return std::format("is longer than {} bytes", kNativeNameCap);
    }
    std::size_t at = 0;
    while (at < text.size()) {
        const std::uint32_t first = static_cast<unsigned char>(text[at]);
        const Lead* const lead = lead_of(first);
        if (lead == nullptr || text.size() - at < lead->length) {
            return "is not valid UTF-8";
        }
        std::uint32_t code = first & lead->payload;
        for (const char next : text.substr(at + 1, lead->length - 1)) {
            const std::uint32_t unit = static_cast<unsigned char>(next);
            if ((unit & kContinuationMask) != kContinuationMarker) {
                return "is not valid UTF-8";
            }
            code = (code << kContinuationBits) | (unit & kContinuationPayload);
        }
        if (code < lead->minimum || code > kLastCodePoint ||
            (code >= kSurrogateFirst && code <= kSurrogateLast)) {
            return "is not valid UTF-8";
        }
        if (is_control(code)) {
            return "holds a control character";
        }
        at += lead->length;
    }
    return std::nullopt;
}

// --- The manifest -----------------------------------------------------------

constexpr std::string_view kFormatName = "lilivy";
constexpr std::string_view kAppName = "Lilivy Jewelry Studio";
constexpr std::string_view kUnits = "mm";
constexpr std::uint64_t kChannelMax = 255;
constexpr std::size_t kChannels = 3;

/// The longest key a refusal quotes; a longer one is refused unquoted.
constexpr std::size_t kShownKeyCap = 64;

/// How many numbers a gem's proportions are (`core::ProportionValues`).
constexpr std::size_t kProportionCount = 7;

struct ManifestLayer {
    std::string name;
    std::array<std::uint8_t, kChannels> colour{};
    bool visible = true;
    bool locked = false;
};

/// What a manifest says of a gem, before `core::Gem::make` checks it.
struct ManifestGem {
    core::Cut cut = core::Cut::RoundBrilliant;
    core::GemMaterial material = core::GemMaterial::Diamond;
    std::vector<double> size;  // A diameter, or a length and a width.
    std::array<double, 3> origin{};
    std::array<double, 3> z{};
    std::array<double, 3> x{};
    std::array<double, kProportionCount> proportions{};
};

struct ManifestObject {
    std::string name;
    std::uint64_t layer = 0;
    std::uint64_t shape = 0;
    std::optional<core::Alloy> metal;  // None: plain.
    std::optional<ManifestGem> gem;    // None: not a gem.
};

/// What a manifest says, before any of it is checked against the layer
/// table or the shapes.
struct Manifest {
    std::string app;
    std::vector<ManifestLayer> layers;
    std::uint64_t current_layer = 0;
    std::vector<ManifestObject> objects;
};

// The keys of each object of the manifest, in the order the writer puts
// them; each enum is the index of its key.
enum class RootKey : std::uint8_t { Format, App, Units, Layers, CurrentLayer, Objects };
constexpr std::array<std::string_view, 6> kRootKeys{"format", "app",           "units",
                                                    "layers", "current_layer", "objects"};
constexpr std::array<std::string_view, 6> kRootKinds{
    R"("lilivy")",        "a name", R"("mm")", "an array of layers", "the index of a layer",
    "an array of objects"};

enum class LayerKey : std::uint8_t { Name, Colour, Visible, Locked };
constexpr std::array<std::string_view, 4> kLayerKeys{"name", "colour", "visible", "locked"};
constexpr std::array<std::string_view, 4> kLayerKinds{"a name", "three channels from 0 to 255",
                                                      "true or false", "true or false"};

// An object's keys of each version: "metal" from version 2, "gem" from
// version 3. The keys of a version are a prefix of the next one's.
enum class ObjectKey : std::uint8_t { Name, Layer, Shape, Metal, Gem };
constexpr std::array<std::string_view, 5> kObjectKeys{"name", "layer", "shape", "metal", "gem"};
constexpr std::array<std::string_view, 5> kObjectKinds{
    "a name", "the index of a layer", "the index of a shape", "null or the name of an alloy",
    "null or a gem"};
constexpr std::size_t kVersion1ObjectKeys = 3;
constexpr std::size_t kVersion2ObjectKeys = 4;
constexpr std::uint32_t kMetalVersion = 2;  // The first version whose objects have "metal".
constexpr std::uint32_t kGemVersion = 3;    // The first version whose objects have "gem".

// A gem's keys, and those of its proportions, each in `ProportionValues`'
// order.
enum class GemKey : std::uint8_t { Cut, Material, Size, Origin, Z, X, Proportions };
constexpr std::array<std::string_view, 7> kGemKeys{"cut", "material", "size",       "origin",
                                                   "z",   "x",        "proportions"};
constexpr std::array<std::string_view, 7> kGemKinds{"the name of a cut",
                                                    "the name of a gem material",
                                                    "one or two numbers",
                                                    "three numbers",
                                                    "three numbers",
                                                    "three numbers",
                                                    "an object of seven numbers"};
constexpr std::array<std::string_view, kProportionCount> kProportionKeys{
    "table", "crown_angle", "pavilion_angle", "girdle", "star", "lower_half", "culet"};

/// The three numbers of `gem` that `key` names: its frame's origin, z or x
/// (`Origin`, `Z` and `X`, the only keys it is asked for).
std::array<double, 3>& triple_of(ManifestGem& gem, GemKey key) noexcept {
    switch (key) {
        case GemKey::Origin:
            return gem.origin;
        case GemKey::Z:
            return gem.z;
        default:
            return gem.x;
    }
}

/// The numbers of a gem's size: a diameter, or a length and a width.
constexpr std::size_t kMostSizeNumbers = 2;

/// A value of the manifest that is not an object or an array.
using Scalar = std::variant<std::nullptr_t, bool, std::int64_t, std::uint64_t, double, std::string>;

/// How many of `kObjectKeys` a file of format `version` has.
constexpr std::size_t object_key_count(std::uint32_t version) noexcept {
    if (version < kMetalVersion) {
        return kVersion1ObjectKeys;
    }
    return version < kGemVersion ? kVersion2ObjectKeys : kObjectKeys.size();
}

/// `value` as a number, if it is one, of whichever kind JSON gave it.
std::optional<double> number_of(const Scalar& value) noexcept {
    if (const auto* real = std::get_if<double>(&value)) {
        return *real;
    }
    if (const auto* whole = std::get_if<std::uint64_t>(&value)) {
        return static_cast<double>(*whole);
    }
    if (const auto* negative = std::get_if<std::int64_t>(&value)) {
        return static_cast<double>(*negative);
    }
    return std::nullopt;
}

/// The manifest's reader: nlohmann::json's SAX interface, so that no DOM
/// of an untrusted file is built and every value is checked as it comes.
///
/// It reads the manifest as a document's shape is fixed (ADR021): an object
/// of known keys, whose layers and objects are arrays of objects of known
/// keys, and whose colours are arrays of three channels. Anything else
/// stops the parse at once, so the depth the parser reaches is bounded by
/// that shape (five: a gem's proportions), whatever the file nests. The first refusal is kept,
/// and is the manifest's error.
class ManifestReader final {
public:
    /// A reader of the manifest of a file of format `version`, which knows
    /// the keys of that version and no others.
    explicit ManifestReader(std::uint32_t version) noexcept
        : object_keys_{std::span{kObjectKeys}.first(object_key_count(version))} {}

    // nlohmann::json's SAX events; each returns whether to read on.
    bool null() { return scalar(Scalar{nullptr}); }
    bool boolean(bool value) { return scalar(Scalar{std::in_place_type<bool>, value}); }
    bool number_integer(std::int64_t value) {
        return scalar(Scalar{std::in_place_type<std::int64_t>, value});
    }
    bool number_unsigned(std::uint64_t value) {
        return scalar(Scalar{std::in_place_type<std::uint64_t>, value});
    }
    bool number_float(double value, const std::string& /*text*/) {
        return scalar(Scalar{std::in_place_type<double>, value});
    }
    bool string(std::string& value) {
        return scalar(Scalar{std::in_place_type<std::string>, value});
    }
    // Binary values come only from the binary formats, never from JSON text.
    bool binary(nlohmann::json::binary_t& /*value*/) { return wrong(); }
    bool start_object(std::size_t /*size*/);
    bool key(const std::string& name);
    bool end_object();
    bool start_array(std::size_t /*size*/);
    bool end_array();
    bool parse_error(std::size_t /*position*/, const std::string& /*last_token*/,
                     const nlohmann::json::exception& error);

    /// The manifest read, or why it was refused.
    [[nodiscard]] std::expected<Manifest, std::string> result() &&;

private:
    /// Where in the manifest's fixed shape the next event lands.
    enum class Where : std::uint8_t {
        BeforeRoot,
        Root,         ///< In the top object, before a key or its end.
        RootValue,    ///< After a key of the top object.
        Layers,       ///< In the array of layers.
        Layer,        ///< In a layer, before a key or its end.
        LayerValue,   ///< After a key of a layer.
        Colour,       ///< In a layer's colour.
        Objects,      ///< In the array of objects.
        Object,       ///< In an object, before a key or its end.
        ObjectValue,  ///< After a key of an object.
        Gem,          ///< In an object's gem, before a key or its end.
        GemValue,     ///< After a key of a gem.
        GemNumbers,   ///< In a gem's size, origin or axis.
        Proportions,  ///< In a gem's proportions, before a key or its end.
        Proportion,   ///< After a key of a gem's proportions.
        AfterRoot,
    };

    bool scalar(const Scalar& value);
    bool root_value(const Scalar& value);
    bool layer_value(const Scalar& value);
    bool object_value(const Scalar& value);
    bool channel(const Scalar& value);
    bool take_name(const Scalar& value, std::string& into);
    bool take_index(const Scalar& value, std::uint64_t& into);
    bool take_flag(const Scalar& value, bool& into);
    bool take_exactly(const Scalar& value, std::string_view expected);
    bool take_metal(const Scalar& value, std::optional<core::Alloy>& into);
    bool gem_value(const Scalar& value);
    bool gem_number(const Scalar& value);
    bool proportion(const Scalar& value);
    /// The gem of the object being read: never null in the states that read
    /// one, which are entered only once it is made.
    [[nodiscard]] ManifestGem* open_gem() noexcept;
    /// The bits of the keys met in the object being read.
    [[nodiscard]] unsigned& seen() noexcept;

    bool take_key(std::span<const std::string_view> keys, const std::string& name, Where next);
    bool complete(std::span<const std::string_view> keys);
    /// `name` as a refusal shows it: quoted if it is short and holds no
    /// control character, else "one not shown".
    [[nodiscard]] static std::string shown(std::string_view name);

    /// Where the value being read sits, as a path: `layers[2].colour`.
    [[nodiscard]] std::string place() const;
    /// The object whose keys are being read, for a sentence: `the manifest`.
    [[nodiscard]] std::string owner() const;
    /// Refuses a value, or an object or array, that the manifest's shape
    /// does not have where it came.
    bool wrong();
    /// Keeps `why` as the manifest's error, if it is the first, and stops.
    bool refuse(std::string why);

    std::span<const std::string_view> object_keys_;  // Of the file's version.
    Manifest manifest_;
    Where where_ = Where::BeforeRoot;
    std::size_t key_ = 0;            // The index of the key whose value comes next.
    unsigned root_seen_ = 0;         // One bit per key of kRootKeys met.
    unsigned item_seen_ = 0;         // One bit per key met, of the layer or object being read.
    unsigned gem_seen_ = 0;          // One bit per key met, of the gem being read.
    unsigned proportions_seen_ = 0;  // One bit per key met, of its proportions.
    std::size_t numbers_ = 0;        // Numbers read of the gem's array being read.
    std::size_t channels_ = 0;       // Channels read of the colour being read.
    std::optional<std::string> error_;
};

bool ManifestReader::scalar(const Scalar& value) {
    bool read = false;
    switch (where_) {
        case Where::RootValue:
            read = root_value(value);
            where_ = Where::Root;
            return read;
        case Where::LayerValue:
            read = layer_value(value);
            where_ = Where::Layer;
            return read;
        case Where::ObjectValue:
            read = object_value(value);
            where_ = Where::Object;
            return read;
        case Where::Colour:
            return channel(value);
        case Where::GemValue:
            read = gem_value(value);
            where_ = Where::Gem;
            return read;
        case Where::GemNumbers:
            return gem_number(value);
        case Where::Proportion:
            read = proportion(value);
            where_ = Where::Proportions;
            return read;
        default:
            return wrong();
    }
}

bool ManifestReader::take_exactly(const Scalar& value, std::string_view expected) {
    const auto* text = std::get_if<std::string>(&value);
    if (text == nullptr || *text != expected) {
        return wrong();
    }
    return true;
}

bool ManifestReader::root_value(const Scalar& value) {
    switch (static_cast<RootKey>(key_)) {
        case RootKey::Format:
            return take_exactly(value, kFormatName);
        case RootKey::App:
            return take_name(value, manifest_.app);
        case RootKey::Units:
            return take_exactly(value, kUnits);
        case RootKey::CurrentLayer:
            return take_index(value, manifest_.current_layer);
        case RootKey::Layers:
        case RootKey::Objects:
            return wrong();
    }
    return wrong();
}

bool ManifestReader::layer_value(const Scalar& value) {
    ManifestLayer& layer = manifest_.layers.back();
    switch (static_cast<LayerKey>(key_)) {
        case LayerKey::Name:
            return take_name(value, layer.name);
        case LayerKey::Visible:
            return take_flag(value, layer.visible);
        case LayerKey::Locked:
            return take_flag(value, layer.locked);
        case LayerKey::Colour:
            return wrong();
    }
    return wrong();
}

bool ManifestReader::object_value(const Scalar& value) {
    ManifestObject& object = manifest_.objects.back();
    switch (static_cast<ObjectKey>(key_)) {
        case ObjectKey::Name:
            return take_name(value, object.name);
        case ObjectKey::Layer:
            return take_index(value, object.layer);
        case ObjectKey::Shape:
            return take_index(value, object.shape);
        case ObjectKey::Metal:
            return take_metal(value, object.metal);
        case ObjectKey::Gem:
            // A gem is an object (`start_object`); the one scalar is null.
            if (!std::holds_alternative<std::nullptr_t>(value)) {
                return wrong();
            }
            object.gem.reset();
            return true;
    }
    return wrong();
}

ManifestGem* ManifestReader::open_gem() noexcept {
    std::optional<ManifestGem>& gem = manifest_.objects.back().gem;
    return gem.has_value() ? gem.operator->() : nullptr;
}

bool ManifestReader::gem_value(const Scalar& value) {
    ManifestGem* const open = open_gem();
    if (open == nullptr) {
        return wrong();
    }
    ManifestGem& gem = *open;
    const auto* text = std::get_if<std::string>(&value);
    switch (static_cast<GemKey>(key_)) {
        case GemKey::Cut: {
            if (text == nullptr) {
                return wrong();
            }
            // The key exactly as the writer writes it, as for an alloy.
            const auto cut = core::parse_cut(*text);
            if (!cut || core::facts(*cut).key != *text) {
                return refuse(std::format("the manifest's {} is no cut this version knows: {}",
                                          place(), shown(*text)));
            }
            gem.cut = *cut;
            return true;
        }
        case GemKey::Material: {
            if (text == nullptr) {
                return wrong();
            }
            const auto material = core::parse_gem_material(*text);
            if (!material || core::facts(*material).key != *text) {
                return refuse(
                    std::format("the manifest's {} is no gem material this version knows: {}",
                                place(), shown(*text)));
            }
            gem.material = *material;
            return true;
        }
        case GemKey::Size:
        case GemKey::Origin:
        case GemKey::Z:
        case GemKey::X:
        case GemKey::Proportions:
            return wrong();  // Arrays and an object, not scalars.
    }
    return wrong();
}

bool ManifestReader::gem_number(const Scalar& value) {
    ManifestGem* const open = open_gem();
    const std::optional<double> number = number_of(value);
    if (open == nullptr || !number) {
        return wrong();
    }
    ManifestGem& gem = *open;
    switch (static_cast<GemKey>(key_)) {
        case GemKey::Size:
            if (gem.size.size() == kMostSizeNumbers) {
                return wrong();
            }
            gem.size.push_back(*number);
            return true;
        case GemKey::Origin:
        case GemKey::Z:
        case GemKey::X: {
            std::array<double, 3>& into = triple_of(gem, static_cast<GemKey>(key_));
            if (numbers_ == into.size()) {
                return wrong();
            }
            into.at(numbers_) = *number;
            ++numbers_;
            return true;
        }
        default:
            return wrong();
    }
}

bool ManifestReader::proportion(const Scalar& value) {
    ManifestGem* const gem = open_gem();
    const std::optional<double> number = number_of(value);
    if (gem == nullptr || !number) {
        return wrong();
    }
    gem->proportions.at(key_) = *number;
    return true;
}

unsigned& ManifestReader::seen() noexcept {
    switch (where_) {
        case Where::Root:
            return root_seen_;
        case Where::Gem:
            return gem_seen_;
        case Where::Proportions:
            return proportions_seen_;
        default:
            return item_seen_;
    }
}

bool ManifestReader::channel(const Scalar& value) {
    const auto* number = std::get_if<std::uint64_t>(&value);
    if (number == nullptr || *number > kChannelMax || channels_ == kChannels) {
        return wrong();
    }
    manifest_.layers.back().colour.at(channels_) = static_cast<std::uint8_t>(*number);
    ++channels_;
    return true;
}

bool ManifestReader::take_name(const Scalar& value, std::string& into) {
    const auto* text = std::get_if<std::string>(&value);
    if (text == nullptr) {
        return wrong();
    }
    if (const auto why = name_refusal(*text)) {
        return refuse(std::format("the manifest's {} {}", place(), *why));
    }
    into = *text;
    return true;
}

bool ManifestReader::take_index(const Scalar& value, std::uint64_t& into) {
    const auto* number = std::get_if<std::uint64_t>(&value);
    if (number == nullptr) {
        return wrong();
    }
    into = *number;
    return true;
}

bool ManifestReader::take_flag(const Scalar& value, bool& into) {
    const auto* flag = std::get_if<bool>(&value);
    if (flag == nullptr) {
        return wrong();
    }
    into = *flag;
    return true;
}

bool ManifestReader::take_metal(const Scalar& value, std::optional<core::Alloy>& into) {
    if (std::holds_alternative<std::nullptr_t>(value)) {
        into.reset();
        return true;
    }
    const auto* text = std::get_if<std::string>(&value);
    if (text == nullptr) {
        return wrong();
    }
    // The key exactly as the writer writes it: the command line forgives
    // a letter's case, the file does not.
    const auto alloy = core::parse_alloy(*text);
    if (!alloy) {
        return refuse(std::format("the manifest's {} is no alloy this version knows: {}", place(),
                                  shown(*text)));
    }
    if (const std::string_view written = core::facts(*alloy).key; written != *text) {
        return refuse(std::format("the manifest's {} must be written \"{}\", in lower case",
                                  place(), written));
    }
    into = *alloy;
    return true;
}

std::string ManifestReader::shown(std::string_view name) {
    const bool showable = name.size() <= kShownKeyCap && !name_refusal(name);
    return showable ? std::format("\"{}\"", name) : "one not shown";
}

bool ManifestReader::take_key(std::span<const std::string_view> keys, const std::string& name,
                              Where next) {
    unsigned& met = seen();
    const auto found = std::ranges::find(keys, name);
    if (found == keys.end()) {
        return refuse(
            std::format("{} holds a key this version does not know: {}", owner(), shown(name)));
    }
    const auto index = static_cast<std::size_t>(std::distance(keys.begin(), found));
    const unsigned bit = 1U << index;
    if ((met & bit) != 0) {
        return refuse(std::format("{} holds \"{}\" twice", owner(), *found));
    }
    met |= bit;
    key_ = index;
    where_ = next;
    return true;
}

bool ManifestReader::complete(std::span<const std::string_view> keys) {
    const unsigned met = seen();
    for (std::size_t index = 0; index < keys.size(); ++index) {
        if ((met & (1U << index)) == 0) {
            return refuse(std::format("{} lacks \"{}\"", owner(), keys[index]));
        }
    }
    return true;
}

bool ManifestReader::start_object(std::size_t /*size*/) {
    switch (where_) {
        case Where::BeforeRoot:
            where_ = Where::Root;
            return true;
        case Where::Layers:
            if (manifest_.layers.size() == kNativeLayerCap) {
                return refuse(std::format(
                    "the manifest holds more than {} layers, the most a document file holds",
                    kNativeLayerCap));
            }
            manifest_.layers.emplace_back();
            item_seen_ = 0;
            where_ = Where::Layer;
            return true;
        case Where::Objects:
            if (manifest_.objects.size() == kNativeObjectCap) {
                return refuse(std::format(
                    "the manifest holds more than {} objects, the most a document file holds",
                    kNativeObjectCap));
            }
            manifest_.objects.emplace_back();
            item_seen_ = 0;
            where_ = Where::Object;
            return true;
        case Where::ObjectValue:
            if (key_ != static_cast<std::size_t>(ObjectKey::Gem)) {
                return wrong();
            }
            manifest_.objects.back().gem.emplace();
            gem_seen_ = 0;
            where_ = Where::Gem;
            return true;
        case Where::GemValue:
            if (key_ != static_cast<std::size_t>(GemKey::Proportions)) {
                return wrong();
            }
            proportions_seen_ = 0;
            where_ = Where::Proportions;
            return true;
        default:
            return wrong();
    }
}

bool ManifestReader::key(const std::string& name) {
    switch (where_) {
        case Where::Root:
            return take_key(kRootKeys, name, Where::RootValue);
        case Where::Layer:
            return take_key(kLayerKeys, name, Where::LayerValue);
        case Where::Object:
            return take_key(object_keys_, name, Where::ObjectValue);
        case Where::Gem:
            return take_key(kGemKeys, name, Where::GemValue);
        case Where::Proportions:
            return take_key(kProportionKeys, name, Where::Proportion);
        default:
            return wrong();
    }
}

bool ManifestReader::end_object() {
    switch (where_) {
        case Where::Root:
            if (!complete(kRootKeys)) {
                return false;
            }
            where_ = Where::AfterRoot;
            return true;
        case Where::Layer:
            if (!complete(kLayerKeys)) {
                return false;
            }
            where_ = Where::Layers;
            return true;
        case Where::Object:
            if (!complete(object_keys_)) {
                return false;
            }
            where_ = Where::Objects;
            return true;
        case Where::Gem:
            if (!complete(kGemKeys)) {
                return false;
            }
            where_ = Where::Object;
            return true;
        case Where::Proportions:
            if (!complete(kProportionKeys)) {
                return false;
            }
            where_ = Where::Gem;
            return true;
        default:
            return wrong();
    }
}

bool ManifestReader::start_array(std::size_t /*size*/) {
    if (where_ == Where::RootValue && key_ == static_cast<std::size_t>(RootKey::Layers)) {
        where_ = Where::Layers;
        return true;
    }
    if (where_ == Where::RootValue && key_ == static_cast<std::size_t>(RootKey::Objects)) {
        where_ = Where::Objects;
        return true;
    }
    if (where_ == Where::LayerValue && key_ == static_cast<std::size_t>(LayerKey::Colour)) {
        where_ = Where::Colour;
        channels_ = 0;
        return true;
    }
    if (where_ == Where::GemValue && key_ != static_cast<std::size_t>(GemKey::Cut) &&
        key_ != static_cast<std::size_t>(GemKey::Material) &&
        key_ != static_cast<std::size_t>(GemKey::Proportions)) {
        where_ = Where::GemNumbers;
        numbers_ = 0;
        return true;
    }
    return wrong();
}

bool ManifestReader::end_array() {
    switch (where_) {
        case Where::Layers:
        case Where::Objects:
            where_ = Where::Root;
            return true;
        case Where::Colour:
            if (channels_ != kChannels) {
                return wrong();
            }
            where_ = Where::Layer;
            return true;
        case Where::GemNumbers: {
            // A size of one number or two; a point or an axis of three.
            const bool size = key_ == static_cast<std::size_t>(GemKey::Size);
            const ManifestGem* const gem = open_gem();
            const std::size_t count = size && gem != nullptr ? gem->size.size() : numbers_;
            if (gem == nullptr || (size ? count == 0 : count != 3)) {
                return wrong();
            }
            where_ = Where::Gem;
            return true;
        }
        default:
            return wrong();
    }
}

bool ManifestReader::parse_error(std::size_t /*position*/, const std::string& /*last_token*/,
                                 const nlohmann::json::exception& error) {
    // The library's message ends with the bytes it read last, which are the
    // file's and may be anything, and starts with a tag for programs: both
    // are cut. A number too large for any type is quoted whole in the
    // message (out_of_range.406), and a file can make it megabytes long, so
    // what is left is cut short too.
    constexpr std::size_t kShownMessageCap = 160;
    std::string_view message = error.what();
    if (const auto bytes = message.find("; last read"); bytes != std::string_view::npos) {
        message = message.substr(0, bytes);
    }
    if (const auto tag = message.find("] "); tag != std::string_view::npos) {
        message.remove_prefix(tag + 2);
    }
    const bool cut = message.size() > kShownMessageCap;
    return refuse(std::format("the manifest is not valid JSON: {}{}",
                              message.substr(0, kShownMessageCap), cut ? "..." : ""));
}

std::expected<Manifest, std::string> ManifestReader::result() && {
    if (error_) {
        return std::unexpected(*std::move(error_));
    }
    if (where_ != Where::AfterRoot) {
        return std::unexpected("the manifest ends before its object does");
    }
    return std::move(manifest_);
}

std::string ManifestReader::place() const {
    switch (where_) {
        case Where::LayerValue:
            return std::format("layers[{}].{}", manifest_.layers.size() - 1, kLayerKeys.at(key_));
        case Where::Colour:
            return std::format("layers[{}].colour", manifest_.layers.size() - 1);
        case Where::ObjectValue:
            return std::format("objects[{}].{}", manifest_.objects.size() - 1,
                               kObjectKeys.at(key_));
        case Where::GemValue:
        case Where::GemNumbers:
            return std::format("objects[{}].gem.{}", manifest_.objects.size() - 1,
                               kGemKeys.at(key_));
        case Where::Proportion:
            return std::format("objects[{}].gem.proportions.{}", manifest_.objects.size() - 1,
                               kProportionKeys.at(key_));
        default:
            return std::string{kRootKeys.at(key_)};
    }
}

std::string ManifestReader::owner() const {
    switch (where_) {
        case Where::Layer:
            return std::format("the manifest's layers[{}]", manifest_.layers.size() - 1);
        case Where::Object:
            return std::format("the manifest's objects[{}]", manifest_.objects.size() - 1);
        case Where::Gem:
            return std::format("the manifest's objects[{}].gem", manifest_.objects.size() - 1);
        case Where::Proportions:
            return std::format("the manifest's objects[{}].gem.proportions",
                               manifest_.objects.size() - 1);
        default:
            return "the manifest";
    }
}

bool ManifestReader::wrong() {
    switch (where_) {
        case Where::RootValue:
            return refuse(
                std::format("the manifest's {} must be {}", place(), kRootKinds.at(key_)));
        case Where::LayerValue:
            return refuse(
                std::format("the manifest's {} must be {}", place(), kLayerKinds.at(key_)));
        case Where::ObjectValue:
            return refuse(
                std::format("the manifest's {} must be {}", place(), kObjectKinds.at(key_)));
        case Where::GemValue:
        case Where::GemNumbers:
            return refuse(std::format("the manifest's {} must be {}", place(), kGemKinds.at(key_)));
        case Where::Proportion:
            return refuse(std::format("the manifest's {} must be a number", place()));
        case Where::Gem:
        case Where::Proportions:
            return refuse(std::format("{} must hold keys and values", owner()));
        case Where::Colour:
            return refuse(std::format("the manifest's {} must be {}", place(),
                                      kLayerKinds.at(static_cast<std::size_t>(LayerKey::Colour))));
        case Where::Layers:
            return refuse("each of the manifest's layers must be an object");
        case Where::Objects:
            return refuse("each of the manifest's objects must be an object");
        default:
            return refuse("the manifest must be one JSON object");
    }
}

bool ManifestReader::refuse(std::string why) {
    if (!error_) {
        error_ = std::move(why);
    }
    return false;
}

/// The manifest `text` holds, or why it cannot be read.
std::expected<Manifest, std::string> parse_manifest(const std::string& text,
                                                    std::uint32_t version) {
    ManifestReader reader{version};
    nlohmann::json::sax_parse(text.begin(), text.end(), &reader);
    return std::move(reader).result();
}

/// Why the manifest's indices do not fit its layers and the `shapes` shapes
/// the file holds; nothing if they do. Every shape must be some object's.
std::optional<std::string> index_refusal(const Manifest& manifest, std::uint64_t shapes) {
    if (manifest.layers.empty()) {
        return "the manifest holds no layer";
    }
    if (manifest.current_layer >= manifest.layers.size()) {
        return "the manifest's current_layer is not the index of a layer";
    }
    // One shape per object, in order, as the writer puts them: an object
    // that named another's shape would mesh it again, so a small file
    // could name one detailed shape a hundred thousand times.
    if (manifest.objects.size() != shapes) {
        return std::format("the manifest has {} objects for {} shapes", manifest.objects.size(),
                           shapes);
    }
    for (std::size_t index = 0; index < manifest.objects.size(); ++index) {
        const ManifestObject& object = manifest.objects[index];
        if (object.layer >= manifest.layers.size()) {
            return std::format("the manifest's objects[{}].layer is not the index of a layer",
                               index);
        }
        if (object.shape != index) {
            return std::format("the manifest's objects[{}].shape is not {}, its own", index, index);
        }
    }
    return std::nullopt;
}

// --- The document -----------------------------------------------------------

/// Why the layer table or the model refused an edit the reader made.
std::string_view edit_refusal(const EditError& error) {
    if (const auto* layer = std::get_if<LayerError>(&error)) {
        switch (*layer) {
            case LayerError::EmptyName:
                return "a layer's name is empty";
            case LayerError::DuplicateName:
                return "two layers have the same name";
            default:
                return "the layer table refuses it";
        }
    }
    return "the model refuses it";
}

/// The role `object` states: metal of its alloy, or plain.
core::BodyRole role_of(const ManifestObject& object) {
    if (object.metal) {
        return core::Metal{.alloy = *object.metal};
    }
    return core::Plain{};
}

/// Why `error` refused a gem's values, for a sentence about `objects[i].gem`.
std::string_view gem_refusal(core::GemError error) {
    switch (error) {
        case core::GemError::NotFinite:
            return "holds a value that is not finite";
        case core::GemError::SizeOutOfRange:
            return "has a size outside 0.5 to 30 mm";
        case core::GemError::Ratio:
            return "has a size its cut does not take";
        case core::GemError::ProportionsOutOfRange:
            return "has proportions outside the ranges its cut holds";
        case core::GemError::NotYetSupported:
            return "is of a cut this version cannot make yet";
        case core::GemError::Malformed:
            return "has a malformed size";
    }
    return "is refused";
}

/// The gem `stated` describes, made as `core::Gem::make` makes any; or why
/// not, for a sentence about it.
std::expected<core::Gem, std::string> gem_of(const ManifestGem& stated) {
    const auto size = stated.size.size() == 1
                          ? core::GemSize::diameter(core::Millimetres{stated.size[0]})
                          : core::GemSize::length_width(core::Millimetres{stated.size[0]},
                                                        core::Millimetres{stated.size[1]});
    if (!size) {
        return std::unexpected(std::string{gem_refusal(size.error())});
    }
    const auto point = [](const std::array<double, 3>& values) {
        return core::Point3{.x = values[0], .y = values[1], .z = values[2]};
    };
    const auto vector = [](const std::array<double, 3>& values) {
        return core::Vector3{.x = values[0], .y = values[1], .z = values[2]};
    };
    const auto frame = core::Frame::make(point(stated.origin), vector(stated.z), vector(stated.x));
    if (!frame) {
        return std::unexpected(std::string{"has no frame: its z and x are not two directions"});
    }
    const auto& values = stated.proportions;
    const auto proportions =
        core::Proportions::make(core::ProportionValues{.table = values[0],
                                                       .crown_angle = core::Degrees{values[1]},
                                                       .pavilion_angle = core::Degrees{values[2]},
                                                       .girdle = values[3],
                                                       .star = values[4],
                                                       .lower_half = values[5],
                                                       .culet = values[6]});
    if (!proportions) {
        return std::unexpected(std::string{gem_refusal(proportions.error())});
    }
    auto gem = core::Gem::make(stated.cut, *size, stated.material, *frame, *proportions);
    if (!gem) {
        return std::unexpected(std::string{gem_refusal(gem.error())});
    }
    return *std::move(gem);
}

/// The edit that adds `object`, which states a gem, with `shape` as its
/// solid, once the gem is made again from what the file states and `shape`
/// is found to be its solid (`is_solid_of`: the corners of its facets and
/// their volume): a file whose solid and gem disagree, edited by hand or by
/// another program, cannot carry a false carat or a gem away from its
/// stone. The solid is the file's, not made again (ADR022).
std::expected<Edit, std::string> gem_edit(const ManifestObject& object, const ManifestGem& stated,
                                          core::LayerId layer, const Shape& shape,
                                          core::Millimetres deflection) {
    if (object.metal) {
        return std::unexpected(std::string{" is both metal and a gem"});
    }
    auto gem = gem_of(stated);
    if (!gem) {
        return std::unexpected(std::format("'s gem {}", gem.error()));
    }
    if (const auto fits = is_solid_of(shape, *gem); !fits || !*fits) {
        return std::unexpected(std::string{"'s shape is not the solid of its gem"});
    }
    auto drawn = display(shape, deflection);
    if (!drawn) {
        return std::unexpected(std::format(" cannot be drawn: {}", drawn.error().message));
    }
    return detail::EditAccess::add(edits::AddObject{.name = object.name,
                                                    .layer = layer,
                                                    .shape = shape,
                                                    .mesh = std::move(drawn->mesh),
                                                    .edges = std::move(drawn->edges),
                                                    .snaps = std::move(drawn->snaps),
                                                    .role = *std::move(gem),
                                                    .id = std::nullopt});
}

/// The edit that adds `object`, with `shape` as its shape, on `layer`; or
/// why not, for a sentence about it.
std::expected<Edit, std::string> object_edit(const ManifestObject& object, core::LayerId layer,
                                             const Shape& shape, core::Millimetres deflection) {
    if (object.gem) {
        return gem_edit(object, *object.gem, layer, shape, deflection);
    }
    auto edit = Edit::add_object(object.name, layer, shape, deflection, role_of(object));
    if (!edit) {
        return std::unexpected(
            std::format(" cannot be drawn: {}", std::move(edit).error().message));
    }
    return *std::move(edit);
}

/// The document `manifest` and `shapes` describe, which `index_refusal` has
/// passed, made by pushing edits, so that the layer table and the records
/// check it as they check an edit in the editor. Built in an order a lock
/// cannot refuse: layers, then objects, then visibility, locks and the
/// current layer. With no history, and clean.
std::expected<Document, std::string> build(const Manifest& manifest, std::span<const Shape> shapes,
                                           core::Millimetres deflection) {
    Document document;
    const auto push = [&document](Edit edit,
                                  const std::string& what) -> std::expected<void, std::string> {
        if (auto pushed = document.push(std::move(edit)); !pushed) {
            return std::unexpected(
                std::format("{} is refused: {}", what, edit_refusal(pushed.error())));
        }
        return {};
    };

    // Layer 0 is the table's own, renamed and recoloured; the rest are added.
    std::vector<LayerId> ids;
    ids.reserve(manifest.layers.size());
    for (std::size_t index = 0; index < manifest.layers.size(); ++index) {
        const ManifestLayer& layer = manifest.layers[index];
        const core::Rgb colour{
            .red = layer.colour[0], .green = layer.colour[1], .blue = layer.colour[2]};
        const std::string what = std::format("layers[{}]", index);
        if (index == 0) {
            if (auto renamed =
                    push(Edit::rename_layer(LayerTable::kDefaultLayer, layer.name), what);
                !renamed) {
                return std::unexpected(std::move(renamed).error());
            }
            if (auto recoloured =
                    push(Edit::set_layer_colour(LayerTable::kDefaultLayer, colour), what);
                !recoloured) {
                return std::unexpected(std::move(recoloured).error());
            }
            ids.push_back(LayerTable::kDefaultLayer);
            continue;
        }
        if (auto added = push(Edit::add_layer(layer.name, colour), what); !added) {
            return std::unexpected(std::move(added).error());
        }
        ids.push_back(document.layers().layers().back().id);
    }

    for (std::size_t index = 0; index < manifest.objects.size(); ++index) {
        const ManifestObject& object = manifest.objects[index];
        const std::string what = std::format("objects[{}]", index);
        const LayerId layer = ids.at(static_cast<std::size_t>(object.layer));
        const Shape& shape = shapes[static_cast<std::size_t>(object.shape)];
        auto edit = object_edit(object, layer, shape, deflection);
        if (!edit) {
            return std::unexpected(std::format("{}{}", what, edit.error()));
        }
        if (auto added = push(*std::move(edit), what); !added) {
            return std::unexpected(std::move(added).error());
        }
    }

    for (std::size_t index = 0; index < manifest.layers.size(); ++index) {
        const ManifestLayer& layer = manifest.layers[index];
        const std::string what = std::format("layers[{}]", index);
        if (auto shown = push(Edit::set_layer_visible(ids[index], layer.visible), what); !shown) {
            return std::unexpected(std::move(shown).error());
        }
        if (auto locked = push(Edit::set_layer_locked(ids[index], layer.locked), what); !locked) {
            return std::unexpected(std::move(locked).error());
        }
    }
    const auto current = ids.at(static_cast<std::size_t>(manifest.current_layer));
    if (auto made = push(Edit::set_current_layer(current), "current_layer"); !made) {
        return std::unexpected(std::move(made).error());
    }

    document.clear_history();
    document.mark_clean();
    return document;
}

/// The shape a blob holds, as `import_refusal` takes it; or why not.
std::expected<Shape, std::string> read_shape(std::string blob) {
    auto read = detail::guarded([&blob]() -> std::expected<Shape, GeometryError> {
        std::istringstream stream{std::move(blob)};
        TopoDS_Shape shape;
        BinTools::Read(shape, stream);
        if (shape.IsNull()) {
            return detail::fail(GeometryErrorKind::InvalidArgument, "holds no shape");
        }
        // All of the blob is the shape: nothing is left unread.
        if (stream.peek() != std::istringstream::traits_type::eof()) {
            return detail::fail(GeometryErrorKind::InvalidArgument, "goes on after its shape ends");
        }
        if (auto why = detail::import_refusal(shape)) {
            return detail::fail(GeometryErrorKind::InvalidArgument, *std::move(why));
        }
        return detail::ShapeAccess::wrap(shape);
    });
    if (!read) {
        return std::unexpected(std::move(read).error().message);
    }
    return *std::move(read);
}

// --- The writer --------------------------------------------------------------

/// `gem` as the manifest states it: its cut's and material's keys, its
/// size as one number or two, its frame's origin, z and x, and its
/// proportions by name. Numbers are written as the shortest text that reads
/// back as the same double, so a gem read back is the gem written, but for
/// its frame: `core::Frame::make` makes the read axes unit and square
/// again, which can move them by a few units in the last place.
nlohmann::ordered_json gem_manifest(const core::Gem& gem) {
    const auto triple = [](double x, double y, double z) {
        return nlohmann::ordered_json::array({x, y, z});
    };
    const core::Frame& frame = gem.frame();
    const core::ProportionValues& values = gem.proportions().values();
    nlohmann::ordered_json written = nlohmann::ordered_json::object();
    written["cut"] = std::string{core::facts(gem.cut()).key};
    written["material"] = std::string{core::facts(gem.material()).key};
    written["size"] = gem.size().is_diameter()
                          ? nlohmann::ordered_json::array({gem.size().length().value()})
                          : nlohmann::ordered_json::array(
                                {gem.size().length().value(), gem.size().width().value()});
    written["origin"] = triple(frame.origin().x, frame.origin().y, frame.origin().z);
    written["z"] = triple(frame.z().x, frame.z().y, frame.z().z);
    written["x"] = triple(frame.x().x, frame.x().y, frame.x().z);
    nlohmann::ordered_json proportions = nlohmann::ordered_json::object();
    proportions["table"] = values.table;
    proportions["crown_angle"] = values.crown_angle.value();
    proportions["pavilion_angle"] = values.pavilion_angle.value();
    proportions["girdle"] = values.girdle;
    proportions["star"] = values.star;
    proportions["lower_half"] = values.lower_half;
    proportions["culet"] = values.culet;
    written["proportions"] = std::move(proportions);
    return written;
}

/// The manifest of `document`, or why it cannot be written: what the
/// reader would refuse.
std::expected<std::string, std::string> write_manifest(const Document& document) {
    const auto layers = document.layers().layers();
    const auto objects = document.model().objects();
    if (layers.size() > kNativeLayerCap) {
        return std::unexpected(
            std::format("the document has more than {} layers, the most a document file holds",
                        kNativeLayerCap));
    }
    if (objects.size() > kNativeObjectCap) {
        return std::unexpected(
            std::format("the document has more than {} objects, the most a document file holds",
                        kNativeObjectCap));
    }

    nlohmann::ordered_json written_layers = nlohmann::ordered_json::array();
    for (std::size_t index = 0; index < layers.size(); ++index) {
        const core::Layer& layer = layers[index];
        if (const auto why = name_refusal(layer.name)) {
            return std::unexpected(std::format("the name of layer {} {}", index + 1, *why));
        }
        nlohmann::ordered_json written = nlohmann::ordered_json::object();
        written["name"] = layer.name;
        written["colour"] = {layer.colour.red, layer.colour.green, layer.colour.blue};
        written["visible"] = layer.visible;
        written["locked"] = layer.locked;
        written_layers.push_back(std::move(written));
    }

    nlohmann::ordered_json written_objects = nlohmann::ordered_json::array();
    for (std::size_t index = 0; index < objects.size(); ++index) {
        const Object& object = objects[index];
        if (const auto why = name_refusal(object.name)) {
            return std::unexpected(std::format("the name of object {} {}", index + 1, *why));
        }
        const auto layer = document.layers().position(object.layer);
        if (!layer) {
            return std::unexpected(std::format("object {} is on no layer", index + 1));
        }
        nlohmann::ordered_json written = nlohmann::ordered_json::object();
        written["name"] = object.name;
        written["layer"] = *layer;
        written["shape"] = index;  // One shape per object, in order.
        if (const auto* metal = std::get_if<core::Metal>(&object.role)) {
            written["metal"] = std::string{core::facts(metal->alloy).key};
        } else {
            written["metal"] = nullptr;
        }
        if (const auto* gem = std::get_if<core::Gem>(&object.role)) {
            written["gem"] = gem_manifest(*gem);
        } else {
            written["gem"] = nullptr;
        }
        written_objects.push_back(std::move(written));
    }

    nlohmann::ordered_json manifest = nlohmann::ordered_json::object();
    manifest["format"] = std::string{kFormatName};
    manifest["app"] = std::string{kAppName};
    manifest["units"] = std::string{kUnits};
    manifest["layers"] = std::move(written_layers);
    manifest["current_layer"] = document.layers().position(document.layers().current()).value_or(0);
    manifest["objects"] = std::move(written_objects);
    return manifest.dump(2);
}

void write_bytes(std::ostream& out, std::span<const char> bytes) {
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

/// Writes a document file of `manifest` and `blobs` to `out`, and closes
/// it; returns whether all of it was written.
bool write_file(std::ofstream& out, const std::string& manifest,
                std::span<const std::string> blobs) {
    write_bytes(out, kMagic);
    write_bytes(out, little_endian<kVersionBytes>(kNativeVersion));
    write_bytes(out, little_endian<kLengthBytes>(manifest.size()));
    write_bytes(out, manifest);
    write_bytes(out, little_endian<kLengthBytes>(blobs.size()));
    for (const std::string& blob : blobs) {
        write_bytes(out, little_endian<kLengthBytes>(blob.size()));
        write_bytes(out, blob);
    }
    out.close();
    return !out.fail();
}

// --- Files --------------------------------------------------------------------

/// `path` in UTF-8, for a message.
std::string utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    std::string converted;
    converted.reserve(text.size());
    std::ranges::transform(text, std::back_inserter(converted),
                           [](char8_t unit) { return static_cast<char>(unit); });
    return converted;
}

/// Why a file larger than `kNativeFileCap` is refused: unread when `is` is
/// "is", unwritten when it is "would be".
std::string too_large(std::string_view is = "is") {
    constexpr std::uintmax_t kMebibyte = std::uintmax_t{1024} * 1024;
    return std::format("the file {} larger than {} MiB, the most a document file may be", is,
                       kNativeFileCap / kMebibyte);
}

/// An error about the file at `path`: its name, then `what`.
std::unexpected<GeometryError> file_error(const std::filesystem::path& path, GeometryErrorKind kind,
                                          std::string_view what) {
    return detail::fail(kind, std::format("{}: {}", utf8(path.filename()), what));
}

// --- The reader -----------------------------------------------------------------

/// The header and the manifest of the file `in` holds, `left` bytes of it
/// still to read; or why they are refused.
std::expected<Manifest, std::string> read_manifest(std::istream& in, std::uintmax_t& left) {
    const auto magic = take(in, left, kMagic.size());
    if (!magic || !std::ranges::equal(*magic, kMagic)) {
        return std::unexpected("the file is not a Lilivy document");
    }
    const auto version = take_number(in, left, kVersionBytes);
    const auto length = take_number(in, left, kLengthBytes);
    if (!version || !length) {
        return std::unexpected("the file's header is cut short");
    }
    if (*version > kNativeVersion) {
        return std::unexpected(
            std::format("the file is of format version {}, newer than this "
                        "version reads ({}): it was written by a newer Lilivy",
                        *version, kNativeVersion));
    }
    if (*version == 0) {
        return std::unexpected("the file states format version 0, which does not exist");
    }
    if (*length > kNativeManifestCap) {
        return std::unexpected(
            std::format("the manifest is longer than {} bytes", kNativeManifestCap));
    }
    if (*length > left) {
        return std::unexpected("the manifest's length runs past the end of the file");
    }
    const auto text = take(in, left, *length);
    if (!text) {
        return std::unexpected("the manifest is cut short");
    }
    return parse_manifest(*text, static_cast<std::uint32_t>(*version));
}

/// The shape table of the file `in` holds, `left` bytes of it still to
/// read, every shape read and checked, as `manifest`'s indices name them;
/// or why it is refused. The table must end the file.
std::expected<std::vector<Shape>, std::string> read_shapes(std::istream& in, std::uintmax_t& left,
                                                           const Manifest& manifest) {
    const auto count = take_number(in, left, kLengthBytes);
    if (!count) {
        return std::unexpected("the shape table is cut short");
    }
    if (*count > kNativeObjectCap) {
        return std::unexpected(std::format("the file holds more than {} shapes", kNativeObjectCap));
    }
    if (auto why = index_refusal(manifest, *count)) {
        return std::unexpected(*std::move(why));
    }
    std::vector<Shape> shapes;
    shapes.reserve(static_cast<std::size_t>(*count));
    for (std::uint64_t index = 0; index < *count; ++index) {
        const auto length = take_number(in, left, kLengthBytes);
        if (!length) {
            return std::unexpected("the shape table is cut short");
        }
        if (*length > left) {
            return std::unexpected(
                std::format("shape {}'s length runs past the end of the file", index));
        }
        auto blob = take(in, left, *length);
        if (!blob) {
            return std::unexpected(std::format("shape {} is cut short", index));
        }
        auto shape = read_shape(*std::move(blob));
        if (!shape) {
            return std::unexpected(std::format("shape {} {}", index, shape.error()));
        }
        shapes.push_back(*std::move(shape));
    }
    // Past the size the file had when it was measured, too: a file that
    // grew since is not read in part.
    if (left != 0 || in.peek() != std::istream::traits_type::eof()) {
        return std::unexpected("the file goes on after its last shape");
    }
    return shapes;
}

}  // namespace

namespace detail {

std::expected<Document, GeometryError> read_document(std::istream& in, std::uintmax_t size,
                                                     const std::string& name,
                                                     core::Millimetres deflection) noexcept {
    return guarded([&]() -> std::expected<Document, GeometryError> {
        const auto refuse = [&name](std::string_view what) {
            return fail(GeometryErrorKind::InvalidArgument, std::format("{}: {}", name, what));
        };
        if (!std::isfinite(deflection.value()) || deflection.value() < kDeflectionFloor.value()) {
            return fail(GeometryErrorKind::InvalidArgument,
                        std::format("the deflection must be at least {} mm, not {}",
                                    kDeflectionFloor.value(), deflection.value()));
        }
        if (size > kNativeFileCap) {
            return refuse(too_large());
        }
        std::uintmax_t left = size;
        const auto manifest = read_manifest(in, left);
        if (!manifest) {
            return refuse(manifest.error());
        }
        const auto shapes = read_shapes(in, left, *manifest);
        if (!shapes) {
            return refuse(shapes.error());
        }
        auto document = build(*manifest, *shapes, deflection);
        if (!document) {
            return refuse(document.error());
        }
        return *std::move(document);
    });
}

}  // namespace detail

std::expected<void, GeometryError> save_document(const std::filesystem::path& path,
                                                 const Document& document) noexcept {
    return detail::guarded([&]() -> std::expected<void, GeometryError> {
        const auto manifest = write_manifest(document);
        if (!manifest) {
            return file_error(path, GeometryErrorKind::InvalidArgument, manifest.error());
        }
        // The reader's byte caps, as its counts and names are kept above:
        // a file is never written that cannot be read back.
        if (manifest->size() > kNativeManifestCap) {
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              std::format("the manifest would be longer than {} bytes, the most "
                                          "a document file holds",
                                          kNativeManifestCap));
        }
        std::uintmax_t file_size =
            kMagic.size() + kVersionBytes + kLengthBytes + manifest->size() + kLengthBytes;
        std::vector<std::string> blobs;
        blobs.reserve(document.model().objects().size());
        for (const Object& object : document.model().objects()) {
            std::ostringstream blob;
            BinTools::Write(detail::ShapeAccess::occt(object.shape), blob, false, false,
                            kShapeFormat);
            blobs.push_back(std::move(blob).str());
            file_size += kLengthBytes + blobs.back().size();
            if (file_size > kNativeFileCap) {
                return file_error(path, GeometryErrorKind::InvalidArgument, too_large("would be"));
            }
        }

        // Written beside the file, then renamed over it: a failure on the
        // way leaves the file that was there whole.
        std::filesystem::path written = path;
        written += ".tmp";
        std::ofstream out{written, std::ios::binary | std::ios::trunc};
        if (!out) {
            // Nothing was made, so nothing is removed: what holds the name
            // is not ours.
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              "the file cannot be written");
        }
        std::error_code ignored;
        if (!write_file(out, *manifest, blobs)) {
            std::filesystem::remove(written, ignored);
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              "the file cannot be written");
        }
        std::error_code error;
        std::filesystem::rename(written, path, error);
        if (error) {
            std::filesystem::remove(written, ignored);
            return file_error(path, GeometryErrorKind::InvalidArgument,
                              "the file cannot be replaced");
        }
        return {};
    });
}

std::expected<Document, GeometryError> load_document(const std::filesystem::path& path,
                                                     core::Millimetres deflection) noexcept {
    return detail::guarded([&]() -> std::expected<Document, GeometryError> {
        std::error_code error;
        const auto status = std::filesystem::status(path, error);
        if (status.type() == std::filesystem::file_type::not_found) {
            return file_error(path, GeometryErrorKind::InvalidArgument, "there is no such file");
        }
        if (error) {
            return file_error(path, GeometryErrorKind::InvalidArgument, "the file cannot be read");
        }
        if (status.type() != std::filesystem::file_type::regular) {
            return file_error(path, GeometryErrorKind::InvalidArgument, "it is not a file");
        }
        const std::uintmax_t size = std::filesystem::file_size(path, error);
        if (error) {
            return file_error(path, GeometryErrorKind::InvalidArgument, "the file cannot be read");
        }
        if (size > kNativeFileCap) {
            return file_error(path, GeometryErrorKind::InvalidArgument, too_large());
        }
        std::ifstream file{path, std::ios::binary};
        if (!file) {
            return file_error(path, GeometryErrorKind::InvalidArgument, "the file cannot be read");
        }
        return detail::read_document(file, size, utf8(path.filename()), deflection);
    });
}

}  // namespace lilivy::geometry
