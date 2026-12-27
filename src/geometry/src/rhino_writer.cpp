// SPDX-License-Identifier: GPL-3.0-or-later
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Shape.hxx>

#include <algorithm>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "file_errors.hpp"
#include "guarded.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/rhino.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "names.hpp"
#include "rhino_include.hpp"
#include "rhino_out.hpp"
#include "shape_access.hpp"

namespace lilivy::geometry {

namespace {

/// The layer of an object whose layer's path holds no name, as the reader
/// names one.
constexpr std::string_view kDefaultLayerName = "Default";
constexpr std::string_view kLayerSeparator = "::";

/// What openNURBS's account of a B-rep it refuses is cut to, in lines.
constexpr std::size_t kQuotedLogLines = 4;

std::unexpected<GeometryError> cancelled(const std::filesystem::path& path) {
    return detail::fail(GeometryErrorKind::Cancelled,
                        core::marked("Message", "the export of %1 was cancelled"),
                        detail::utf8(path.filename()));
}

std::string utf8_of(const ON_wString& text) {
    const ON_String converted{text};
    const int length = converted.Length();
    if (length <= 0) {
        return {};
    }
    return std::string{converted.Array(), static_cast<std::size_t>(length)};
}

/// `text`, a cleaned name, as Rhino takes one: trimmed of white space at
/// its ends, as Rhino trims one, with `^` before a first character Rhino
/// refuses there (a bracket), as openNURBS repairs one
/// (`ON_3dmObjectAttributes::SetName`). Empty if nothing is left.
ON_wString rhino_name(const std::string& text) {
    ON_wString name{text.c_str()};
    name.TrimLeftAndRight();
    if (name.IsEmpty() || ON_ModelComponent::IsValidComponentName(name)) {
        return name;
    }
    ON_wString prefixed{L"^"};
    prefixed += name;
    return ON_ModelComponent::IsValidComponentName(prefixed) ? prefixed : ON_wString{};
}

ON_Color on_colour(const core::Rgb& colour) {
    return ON_Color{colour.red, colour.green, colour.blue};
}

/// openNURBS's account of why it refuses something, on one line: its
/// first `kQuotedLogLines` lines that say anything, trimmed and joined.
std::string account_of(const ON_wString& log) {
    const std::string text = utf8_of(log);
    std::string account;
    std::size_t quoted = 0;
    std::size_t from = 0;
    while (from < text.size() && quoted < kQuotedLogLines) {
        const std::size_t end = std::min(text.find('\n', from), text.size());
        std::string_view line = std::string_view{text}.substr(from, end - from);
        const auto first = line.find_first_not_of(" \t\r");
        if (first != std::string_view::npos) {
            line.remove_prefix(first);
            line.remove_suffix(line.size() - line.find_last_not_of(" \t\r") - 1);
            account += account.empty() ? "" : " ";
            account += line;
            ++quoted;
        }
        from = end + 1;
    }
    return account;
}

/// A layer written, by its full path.
struct Layer {
    int index = 0;
    ON_UUID id = ON_nil_uuid;
    core::Rgb colour;
};

/// The layers of the model being written: one for each level of every
/// path asked for, each under the one above it, made once.
class Layers {
public:
    explicit Layers(ONX_Model& model) : model_{&model} {}

    /// The layer whose full path is `path`, made with those above it if
    /// none is yet, in `colour`. Nothing if openNURBS refuses one.
    [[nodiscard]] std::optional<Layer> layer(const std::string& path, const core::Rgb& colour) {
        std::vector<ON_wString> levels;
        for (std::size_t from = 0; from <= path.size();) {
            const std::size_t end = std::min(path.find(kLayerSeparator, from), path.size());
            if (ON_wString level = rhino_name(path.substr(from, end - from)); level.IsNotEmpty()) {
                levels.push_back(std::move(level));
            }
            from = end + kLayerSeparator.size();
        }
        if (levels.empty()) {
            levels.emplace_back(std::string{kDefaultLayerName}.c_str());
        }
        std::string full;
        std::optional<Layer> above;
        for (const ON_wString& level : levels) {
            full += full.empty() ? "" : std::string{kLayerSeparator};
            full += utf8_of(level);
            if (const auto known = made_.find(full); known != made_.end()) {
                above = known->second;
                continue;
            }
            ON_Layer adding;
            adding.SetName(level);
            adding.SetColor(on_colour(colour));
            if (above) {
                adding.SetParentLayerId(above->id);
            }
            constexpr bool kResolveConflicts = true;
            const ON_ModelComponentReference added =
                model_->AddModelComponent(adding, kResolveConflicts);
            const ON_Layer* const made = ON_Layer::Cast(added.ModelComponent());
            if (made == nullptr) {
                return std::nullopt;
            }
            above = Layer{.index = made->Index(), .id = made->Id(), .colour = colour};
            made_.emplace(full, *above);
        }
        return above;
    }

private:
    ONX_Model* model_;
    std::map<std::string, Layer> made_;
};

/// The attributes `object` is written with, on `layer`.
ON_3dmObjectAttributes attributes_of(const ExportObject& object, const Layer& layer) {
    ON_3dmObjectAttributes attributes;
    attributes.m_layer_index = layer.index;
    constexpr bool kFixInvalidName = false;  // `rhino_name` has.
    attributes.SetName(rhino_name(detail::clean_name(object.name)), kFixInvalidName);
    if (object.colour == layer.colour) {
        attributes.SetColorSource(ON::color_from_layer);
    } else {
        attributes.SetColorSource(ON::color_from_object);
        attributes.m_color = on_colour(object.colour);
    }
    return attributes;
}

/// What an error about `object`, the `number`th, calls it: its name, else
/// its number.
core::Message label_of(const ExportObject& object, std::size_t number) {
    const std::string name = detail::clean_name(object.name);
    return name.empty() ? core::Message{core::marked("Message", "object %1"), number}
                        : core::Message::verbatim(name);
}

/// `geometry` added to `model` as an object with `attributes`, if openNURBS
/// finds it valid; else why not.
std::optional<core::Message> add_valid(ONX_Model& model, const ON_Geometry& geometry,
                                       const ON_3dmObjectAttributes& attributes) {
    ON_wString log_text;
    ON_TextLog log{log_text};
    if (!geometry.IsValid(&log)) {
        const std::string account = account_of(log_text);
        if (account.empty()) {
            return core::phrase("Message", "is not valid in Rhino's terms");
        }
        return core::Message{core::marked("Message", "is not valid in Rhino's terms: %1"), account};
    }
    if (model.AddModelGeometryComponent(&geometry, &attributes).IsEmpty()) {
        return core::phrase("Message", "cannot be added to a Rhino model");
    }
    return std::nullopt;
}

/// `object`'s shape added to `model` with `attributes`: one B-rep, or its
/// curves. Why not, if it cannot be.
std::expected<std::optional<core::Message>, GeometryError> add_object(
    ONX_Model& model, const ExportObject& object, const ON_3dmObjectAttributes& attributes) {
    // Guarded on its own, so that what the kernel throws names the object.
    return detail::guarded([&]() -> std::expected<std::optional<core::Message>, GeometryError> {
        const TopoDS_Shape& shape = detail::ShapeAccess::occt(object.shape);
        const bool faces = TopExp_Explorer{shape, TopAbs_FACE}.More();
        if (faces && TopExp_Explorer{shape, TopAbs_EDGE, TopAbs_FACE}.More()) {
            return core::phrase(
                "Message", "holds faces and curves outside them, which no one Rhino object does");
        }
        core::Message failure;
        if (faces) {
            const std::unique_ptr<ON_Brep> brep = detail::brep_of(shape, failure);
            if (brep == nullptr) {
                return failure;
            }
            return add_valid(model, *brep, attributes);
        }
        const std::vector<std::unique_ptr<ON_Curve>> curves = detail::curves_of(shape, failure);
        if (curves.empty()) {
            return failure;
        }
        // Added in their order, up to the first openNURBS refuses.
        std::optional<core::Message> why;
        const auto first_refused =
            std::ranges::find_if(curves, [&](const std::unique_ptr<ON_Curve>& curve) {
                why = add_valid(model, *curve, attributes);
                return why.has_value();
            });
        return first_refused == curves.end() ? std::nullopt : why;
    });
}

/// `bytes` written beside `path`, then renamed over it: a failure on the
/// way leaves the file that was there whole.
std::expected<void, GeometryError> write_file(const std::filesystem::path& path,
                                              std::span<const char> bytes) {
    std::filesystem::path written = path;
    written += ".tmp";
    std::error_code ignored;
    {
        std::ofstream out{written, std::ios::binary | std::ios::trunc};
        if (!out) {
            return detail::file_error(path, GeometryErrorKind::InvalidArgument,
                                      core::marked("Message", "the file cannot be written"));
        }
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        // Closed here, and checked: the last bytes can fail to reach the
        // disk at the close, after the write said nothing.
        out.close();
        if (!out) {
            std::filesystem::remove(written, ignored);
            return detail::file_error(path, GeometryErrorKind::InvalidArgument,
                                      core::marked("Message", "the file cannot be written"));
        }
    }
    std::error_code error;
    std::filesystem::rename(written, path, error);
    if (error) {
        std::filesystem::remove(written, ignored);
        return detail::file_error(path, GeometryErrorKind::InvalidArgument,
                                  core::marked("Message", "the file cannot be replaced"));
    }
    return {};
}

/// `objects` added to `model`, each on its layer, polling `interrupt`
/// before each: one stage each of `objects.size() + 1`, writing the file
/// the last. The first refusal, naming its object, or `Cancelled`.
std::expected<void, GeometryError> add_objects(ONX_Model& model, const std::filesystem::path& path,
                                               std::span<const ExportObject> objects,
                                               const Interrupt& interrupt) {
    Layers layers{model};
    const std::size_t stages = objects.size() + 1;
    for (std::size_t index = 0; index < objects.size(); ++index) {
        if (interrupt.stopped()) {
            return cancelled(path);
        }
        interrupt.stage(index, stages);
        const ExportObject& object = objects[index];
        const core::Message label = label_of(object, index + 1);
        const auto layer = layers.layer(detail::clean_name(object.layer), object.colour);
        if (!layer) {
            return detail::file_error(
                path, GeometryErrorKind::InvalidArgument,
                core::marked("Message", "'%1' is on a layer Rhino cannot hold"), label);
        }
        auto added = add_object(model, object, attributes_of(object, *layer));
        if (!added) {
            return detail::file_error(path, GeometryErrorKind::InvalidArgument,
                                      core::marked("Message", "'%1' cannot be converted: %2"),
                                      label, added.error().message);
        }
        if (const std::optional<core::Message>& why = *added; why.has_value()) {
            //: %1 is the name of an object, %2 what is wrong with it ("holds…").
            return detail::file_error(path, GeometryErrorKind::InvalidArgument,
                                      core::marked("Message", "'%1' %2"), label, *why);
        }
    }
    return {};
}

}  // namespace

std::expected<void, GeometryError> export_3dm(const std::filesystem::path& path,
                                              std::span<const ExportObject> objects,
                                              const RhinoExportOptions& options,
                                              const Interrupt& interrupt) noexcept {
    return detail::guarded([&]() -> std::expected<void, GeometryError> {
        detail::rhino_session();
        if (objects.empty()) {
            return detail::file_error(path, GeometryErrorKind::InvalidArgument,
                                      core::marked("Message", "nothing to write"));
        }
        const int version = options.archive_version;
        if (version != kRhino7Archive && version != kRhino8Archive) {
            return detail::file_error(
                path, GeometryErrorKind::InvalidArgument,
                core::marked("Message",
                             "a .3dm archive of version %1 is not written: %2 (Rhino 7) or %3 "
                             "(Rhino 8) is"),
                version, kRhino7Archive, kRhino8Archive);
        }
        ONX_Model model;
        model.m_properties.m_Application.m_application_name = L"Lilivy Jewelry Studio";
        model.m_settings.m_ModelUnitsAndTolerances.m_unit_system = ON_UnitSystem::Millimeters;
        model.m_settings.m_ModelUnitsAndTolerances.m_absolute_tolerance =
            kModelingTolerance.value();
        if (auto added = add_objects(model, path, objects, interrupt); !added) {
            return added;
        }
        // The last chance to stop: past it, the file is written.
        if (interrupt.stopped()) {
            return cancelled(path);
        }
        interrupt.stage(objects.size(), objects.size() + 1);
        ON_Write3dmBufferArchive archive{0, 0, version, ON::Version()};
        ON_wString log_text;
        ON_TextLog log{log_text};
        if (!model.Write(archive, version, &log)) {
            const std::string account = account_of(log_text);
            if (account.empty()) {
                return detail::file_error(
                    path, GeometryErrorKind::KernelFailure,
                    core::marked("Message", "the model could not be put in .3dm form"));
            }
            return detail::file_error(
                path, GeometryErrorKind::KernelFailure,
                core::marked("Message", "the model could not be put in .3dm form: %1"), account);
        }
        return write_file(
            path, std::span{static_cast<const char*>(archive.Buffer()), archive.SizeOfArchive()});
    });
}

}  // namespace lilivy::geometry
