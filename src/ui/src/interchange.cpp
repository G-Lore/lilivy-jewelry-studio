// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/interchange.hpp"

#include <QCoreApplication>
#include <QFileInfo>
#include <QLocale>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <iterator>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/name.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/mesh_import.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/native.hpp"
#include "lilivy/geometry/print.hpp"
#include "lilivy/geometry/rhino.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/file_path.hpp"
#include "lilivy/ui/language.hpp"
#include "lilivy/ui/standard_layers.hpp"

namespace lilivy::ui {
namespace {

enum class FileKind : std::uint8_t { Step, Stl, Rhino };

/// What this file says to the user, in a context of its own that lupdate sees.
struct Texts {
    Q_DECLARE_TR_FUNCTIONS(lilivy::ui::interchange)
};

/// The kind of file `path` names, by its extension, or the reason it names
/// none the application reads.
std::expected<FileKind, QString> kind_of(const QString& path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == u"step" || suffix == u"stp") {
        return FileKind::Step;
    }
    if (suffix == u"stl") {
        return FileKind::Stl;
    }
    if (suffix == u"3dm") {
        return FileKind::Rhino;
    }
    return std::unexpected{
        Texts::tr("%1: choose a .step, .stp, .stl or .3dm file").arg(shown_name(path))};
}

QString cancelled() { return Texts::tr("Cancelled"); }

QString reason(const geometry::GeometryError& error) {
    if (error.kind == geometry::GeometryErrorKind::Cancelled) {
        return cancelled();  // As the job runner says it.
    }
    return translated(error.message);
}

/// Why nothing can be added to the existing layer `id`, naming it, if it is
/// locked: the model would refuse the import with a reason naming no layer.
std::optional<QString> locked(const core::LayerTable& layers, core::LayerId id) {
    const auto layer = layers.layer(id);
    if (!layer || !layer->get().locked) {
        return std::nullopt;
    }
    return Texts::tr("Layer %1 is locked: unlock it to import onto it")
        .arg(QString::fromStdString(layer->get().name));
}

/// The kind of file `path` names, if File > Import reads it into a document
/// whose layers are `layers`; else why not: the name's extension, or, for
/// an STL file, the current layer, which it would go on, locked.
std::expected<FileKind, QString> importable(const core::LayerTable& layers, const QString& path) {
    const auto kind = kind_of(path);
    if (!kind) {
        return std::unexpected{kind.error()};
    }
    if (*kind == FileKind::Stl) {
        if (auto refusal = locked(layers, layers.current())) {
            return std::unexpected{*std::move(refusal)};
        }
    }
    return *kind;
}

/// The layer of `layers` that a file means by `name` (`add_all`), if any.
std::optional<core::LayerId> layer_for(const core::LayerTable& layers, const std::string& name) {
    if (const auto exact = layers.id_of(name)) {
        return exact;
    }
    return standard_layer_named(name).and_then(
        [&layers](StandardLayer layer) { return known_layer(layers, layer); });
}

/// The edit that adds `objects` to a document whose layers are `layers`,
/// each on the layer its file names: an existing layer of that exact name;
/// or, for a name Lilivy gives a layer in some language, the layer that is
/// the same in the document (`known_layer`), so that "Gems" lands on
/// "Gemas"; or one added first, in the group, in the colour of its first object.
/// Polls `interrupt` between the objects, each meshed for display.
std::expected<geometry::Edit, QString> add_all(const core::LayerTable& layers,
                                               std::vector<geometry::ImportedObject> objects,
                                               const geometry::Interrupt& interrupt) {
    // The ids the layers the group adds will get: handed out in order, the
    // first being the table's next (`LayerTable::next_id`).
    std::uint32_t next = layers.next_id().value();
    std::vector<std::pair<std::string, core::LayerId>> added;
    std::vector<geometry::Edit> parts;
    std::vector<core::LayerId> placed;
    placed.reserve(objects.size());
    for (const geometry::ImportedObject& object : objects) {
        if (const auto existing = layer_for(layers, object.layer)) {
            if (auto refusal = locked(layers, *existing)) {
                return std::unexpected{*std::move(refusal)};
            }
            placed.push_back(*existing);
            continue;
        }
        const auto known =
            std::ranges::find(added, object.layer, &std::pair<std::string, core::LayerId>::first);
        if (known != added.end()) {
            placed.push_back(known->second);
            continue;
        }
        const core::LayerId id{next++};
        added.emplace_back(object.layer, id);
        parts.push_back(geometry::Edit::add_layer(object.layer, object.colour));
        placed.push_back(id);
    }
    if (auto refusal = unsaveable(0, layers.layers().size() + added.size())) {
        return std::unexpected{*std::move(refusal)};
    }
    for (std::size_t index = 0; index < objects.size(); ++index) {
        if (interrupt.stopped()) {
            return std::unexpected{cancelled()};
        }
        geometry::ImportedObject& object = objects[index];
        auto addition = geometry::Edit::add_object(std::move(object.name), placed[index],
                                                   object.shape, kDisplayDeflection);
        if (!addition) {
            return std::unexpected{reason(addition.error())};
        }
        parts.push_back(*std::move(addition));
    }
    return geometry::Edit::group(std::move(parts));
}

/// What the user is told was done to an STL file's mesh to make it a shape.
QStringList mesh_notes(const geometry::MeshImportReport& report) {
    QStringList notes;
    if (report.dropped == 1) {
        notes.append(Texts::tr("1 triangle with no area, or met twice, left out"));
    } else if (report.dropped > 1) {
        notes.append(
            Texts::tr("%1 triangles with no area, or met twice, left out").arg(report.dropped));
    }
    if (report.turned == 1) {
        notes.append(Texts::tr("1 triangle turned to face as those round it do"));
    } else if (report.turned > 1) {
        notes.append(
            Texts::tr("%1 triangles turned to face as those round them do").arg(report.turned));
    }
    if (report.united == 1) {
        notes.append(Texts::tr("1 body united with one it overlaps"));
    } else if (report.united > 1) {
        notes.append(Texts::tr("%1 bodies united with ones they overlap").arg(report.united));
    }
    if (report.sewn) {
        notes.append(
            Texts::tr("sewn, as %1 edges were open once welded").arg(report.boundary_edges));
    }
    return notes;
}

std::expected<Import, QString> import_stl_file(const core::LayerTable& layers, const QString& path,
                                               const geometry::Interrupt& interrupt) {
    auto mesh = geometry::import_stl(to_path(path), interrupt);
    if (!mesh) {
        return std::unexpected{reason(mesh.error())};
    }
    // Cleaned as the other readers clean the names their files give.
    auto addition = geometry::Edit::add_object(
        core::clean_name(QFileInfo(path).completeBaseName().toStdString()), layers.current(),
        mesh->shape, kDisplayDeflection);
    if (!addition) {
        return std::unexpected{reason(addition.error())};
    }
    return Import{.edit = *std::move(addition), .objects = 1, .notes = mesh_notes(mesh->report)};
}

std::expected<Import, QString> import_step_file(const core::LayerTable& layers, const QString& path,
                                                const geometry::Interrupt& interrupt) {
    auto objects = geometry::import_step(to_path(path), interrupt);
    if (!objects) {
        return std::unexpected{reason(objects.error())};
    }
    const std::size_t count = objects->size();
    auto edit = add_all(layers, *std::move(objects), interrupt);
    if (!edit) {
        return std::unexpected{edit.error()};
    }
    return Import{.edit = *std::move(edit), .objects = count, .notes = {}};
}

std::expected<Import, QString> import_rhino_file(const core::LayerTable& layers,
                                                 const QString& path,
                                                 const geometry::Interrupt& interrupt) {
    auto read = geometry::import_3dm(to_path(path), interrupt);
    if (!read) {
        return std::unexpected{reason(read.error())};
    }
    QStringList notes;
    for (const core::Message& line : read->report.left_out) {
        notes.append(Texts::tr("left out: %1").arg(translated(line)));
    }
    const std::size_t count = read->objects.size();
    auto edit = add_all(layers, std::move(read->objects), interrupt);
    if (!edit) {
        return std::unexpected{edit.error()};
    }
    return Import{.edit = *std::move(edit), .objects = count, .notes = std::move(notes)};
}

}  // namespace

std::optional<QString> unsaveable(std::size_t objects, std::size_t layers) {
    if (layers > geometry::kNativeLayerCap) {
        return Texts::tr("The design would hold %1 layers, more than the %2 a design file can save")
            .arg(layers)
            .arg(geometry::kNativeLayerCap);
    }
    if (objects > geometry::kNativeObjectCap) {
        return Texts::tr(
                   "The design would hold %1 objects, more than the %2 a design file can save")
            .arg(objects)
            .arg(geometry::kNativeObjectCap);
    }
    return std::nullopt;
}

std::optional<QString> unimportable(const core::LayerTable& layers, const QString& path) {
    auto kind = importable(layers, path);
    if (!kind) {
        return std::move(kind).error();
    }
    return std::nullopt;
}

std::expected<Import, QString> import_file(const core::LayerTable& layers, const QString& path,
                                           const geometry::Interrupt& interrupt) {
    const auto kind = importable(layers, path);
    if (!kind) {
        return std::unexpected{kind.error()};
    }
    if (*kind == FileKind::Stl) {
        return import_stl_file(layers, path, interrupt);
    }
    if (*kind == FileKind::Step) {
        return import_step_file(layers, path, interrupt);
    }
    return import_rhino_file(layers, path, interrupt);
}

std::expected<void, QString> export_file(const geometry::Document& document,
                                         std::span<const geometry::ObjectId> ids,
                                         const QString& path) {
    const auto kind = kind_of(path);
    if (!kind || *kind == FileKind::Rhino) {
        return std::unexpected{
            Texts::tr("%1: choose a .step, .stp or .stl file").arg(shown_name(path))};
    }
    auto found = export_objects(document, ids);
    if (!found) {
        return std::unexpected{std::move(found).error()};
    }
    const std::vector<geometry::ExportObject>& objects = *found;
    if (*kind == FileKind::Step) {
        if (auto written = geometry::export_step(to_path(path), objects); !written) {
            return std::unexpected{reason(written.error())};
        }
        return {};
    }
    std::vector<geometry::Shape> shapes;
    shapes.reserve(objects.size());
    std::ranges::transform(objects, std::back_inserter(shapes), &geometry::ExportObject::shape);
    if (auto written = geometry::export_stl(to_path(path), shapes, kDisplayDeflection, true);
        !written) {
        return std::unexpected{reason(written.error())};
    }
    return {};
}

bool exports_as_job(const QString& path) {
    const auto kind = kind_of(path);
    return kind && *kind == FileKind::Rhino;
}

std::expected<std::vector<geometry::ExportObject>, QString> export_objects(
    const geometry::Document& document, std::span<const geometry::ObjectId> ids) {
    if (ids.empty()) {
        return std::unexpected{Texts::tr("Nothing to export")};
    }
    std::vector<geometry::ExportObject> objects;
    objects.reserve(ids.size());
    for (const geometry::ObjectId id : ids) {
        const auto object = document.model().object(id);
        if (!object) {
            return std::unexpected{describe(geometry::EditError{object.error()})};
        }
        const geometry::Object& found = object->get();
        const auto layer = document.layers().layer(found.layer);
        if (!layer) {
            return std::unexpected{describe(geometry::EditError{layer.error()})};
        }
        objects.push_back(geometry::ExportObject{.name = found.name,
                                                 .layer = layer->get().name,
                                                 .colour = layer->get().colour,
                                                 .shape = found.shape});
    }
    return objects;
}

std::expected<geometry::RhinoExportReport, geometry::GeometryError> export_rhino(
    std::span<const geometry::ExportObject> objects, const QString& path,
    const geometry::Interrupt& interrupt) {
    return geometry::export_3dm(to_path(path), objects, geometry::RhinoExportOptions{}, interrupt);
}

std::expected<PrintOrder, QString> print_order(const geometry::Document& document,
                                               std::span<const geometry::ObjectId> ids,
                                               PrintScope scope, const QString& path) {
    if (QFileInfo(path).suffix().toLower() != u"stl") {
        return std::unexpected{Texts::tr("%1: choose a .stl file to print").arg(shown_name(path))};
    }
    if (ids.empty()) {
        return std::unexpected{Texts::tr("Nothing to print")};
    }
    PrintOrder order;
    PrintExport& print = order.tally;
    for (const geometry::ObjectId id : ids) {
        const auto object = document.model().object(id);
        if (!object) {
            return std::unexpected{describe(geometry::EditError{object.error()})};
        }
        const geometry::Object& found = object->get();
        const QString name = QString::fromStdString(found.name);
        if (std::holds_alternative<core::Gem>(found.role)) {
            ++print.gems_left_out;
            continue;
        }
        if (!geometry::is_solids(found.shape)) {
            if (scope == PrintScope::Everything) {
                ++print.others_left_out;
                continue;
            }
            return std::unexpected{
                Texts::tr("'%1' is not a solid: only closed solids can be printed").arg(name)};
        }
        if (const auto* metal = std::get_if<core::Metal>(&found.role)) {
            const auto designed = geometry::volume(found.shape);
            if (!designed) {
                return std::unexpected{reason(designed.error())};
            }
            ++print.metal_objects;
            order.casts.push_back({.alloy = metal->alloy,
                                   .grams = core::casting_weight(*designed, metal->alloy).value()});
            print.metal_grams += order.casts.back().grams;
        } else {
            order.casts.emplace_back();
        }
        order.ids.push_back(id);
        order.names.append(Texts::tr("%1: %2").arg(order.ids.size()).arg(name));
    }
    if (order.ids.empty()) {
        return std::unexpected{Texts::tr(
            "Nothing to print: no object is a solid, gems aside (they are set, not printed)")};
    }
    return order;
}

namespace {

/// Weighs the metal of `print` again, whose parts `casts` are in part united
/// (`PrintExport::metal_grams`).
void weigh_unions(PrintExport& print, std::span<const PrintOrder::Cast> casts) {
    const geometry::PrintReport& report = print.report;
    // A part in no union weighs what it did; one of whose solids some are,
    // what the others do.
    std::vector<double> grams(casts.size());
    std::ranges::transform(casts, grams.begin(), &PrintOrder::Cast::grams);
    for (const geometry::PrintUnion& each : report.unions) {
        for (const std::size_t input : each.inputs) {
            const std::optional<core::Alloy>& alloy = casts[input].alloy;
            grams.at(input) =
                alloy ? core::casting_weight(report.apart.at(input), *alloy).value() : 0.0;
        }
    }
    double total = std::accumulate(grams.begin(), grams.end(), 0.0);
    for (const geometry::PrintUnion& each : report.unions) {
        std::optional<core::Alloy> sole;
        bool mixed = false;
        double one_by_one = 0.0;
        for (std::size_t index = 0; index < each.inputs.size(); ++index) {
            if (const std::optional<core::Alloy>& alloy = casts[each.inputs[index]].alloy) {
                mixed = mixed || sole.value_or(*alloy) != *alloy;
                sole = alloy;
                one_by_one += core::casting_weight(each.parts[index], *alloy).value();
            }
        }
        if (mixed) {
            total += one_by_one;
            print.metal_approximate = true;
        } else if (sole) {
            total += core::casting_weight(each.volume, *sole).value();
        }
    }
    print.metal_grams = total;
}

}  // namespace

std::expected<PrintExport, geometry::GeometryError> print_shapes(
    std::span<const geometry::Shape> shapes, const PrintOrder& order, const QString& path,
    const geometry::PrintOptions& options, const geometry::Interrupt& interrupt) {
    auto report = geometry::export_print_stl(to_path(path), shapes, options, interrupt);
    if (!report) {
        geometry::GeometryError error = report.error();
        if (error.kind != geometry::GeometryErrorKind::Cancelled && shapes.size() > 1) {
            error.message = core::Message{core::marked("Message", "%1 (%2)"), error.message,
                                          order.names.join(QStringLiteral(", ")).toStdString()};
        }
        return std::unexpected{std::move(error)};
    }
    PrintExport print = order.tally;
    print.report = *report;
    print.shrinkage = options.shrinkage;
    if (!report->unions.empty()) {
        weigh_unions(print, order.casts);
    }
    return print;
}

QString print_summary(const PrintExport& print) {
    constexpr int kVolumeDecimals = 2;
    constexpr int kSizeDecimals = 2;
    constexpr int kWeightDecimals = 2;  // As the Properties panel shows it.
    constexpr int kScaleDecimals = 4;
    constexpr double kPercent = 100.0;
    const QLocale locale;
    const geometry::PrintReport& report = print.report;
    const auto count = [&locale](std::size_t value) {
        return locale.toString(static_cast<qulonglong>(value));
    };
    QStringList lines;
    lines.append(report.solids == 1
                     ? Texts::tr("1 solid, %1 triangles").arg(count(report.triangles))
                     : Texts::tr("%1 solids, %2 triangles")
                           .arg(count(report.solids), count(report.triangles)));
    if (report.united > 0) {
        lines.append(Texts::tr("%1 overlapping parts united").arg(count(report.united)));
    }
    lines.append(
        Texts::tr("Volume: %1 mm³").arg(locale.toString(report.volume, 'f', kVolumeDecimals)));
    const core::Aabb& box = report.bounds;
    lines.append(Texts::tr("Size: %1 × %2 × %3 mm")
                     .arg(locale.toString(box.max.x - box.min.x, 'f', kSizeDecimals),
                          locale.toString(box.max.y - box.min.y, 'f', kSizeDecimals),
                          locale.toString(box.max.z - box.min.z, 'f', kSizeDecimals)));
    const QString grams = locale.toString(print.metal_grams, 'f', kWeightDecimals);
    if (print.metal_objects == 0) {
        lines.append(Texts::tr("No object is metal: no weight"));
    } else if (print.metal_approximate) {
        lines.append(
            Texts::tr("Metal: about %1 g cast (parts of different alloys overlap)").arg(grams));
    } else {
        lines.append(Texts::tr("Metal: %1 g cast").arg(grams));
    }
    if (print.shrinkage > 0.0) {
        lines.append(Texts::tr("Scaled by %1 for %2 % shrinkage")
                         .arg(locale.toString(report.scale, 'f', kScaleDecimals),
                              locale.toString(print.shrinkage * kPercent, 'g')));
    }
    if (print.gems_left_out == 1) {
        lines.append(Texts::tr("1 gem left out: stones are set, not printed"));
    } else if (print.gems_left_out > 1) {
        lines.append(Texts::tr("%1 gems left out: stones are set, not printed")
                         .arg(count(print.gems_left_out)));
    }
    if (print.others_left_out == 1) {
        lines.append(Texts::tr("1 object that is not a solid left out"));
    } else if (print.others_left_out > 1) {
        lines.append(
            Texts::tr("%1 objects that are not solids left out").arg(count(print.others_left_out)));
    }
    return lines.join(u'\n');
}

QString import_summary(std::size_t objects, const QStringList& notes, const QString& file) {
    return with_notes(objects == 1
                          ? Texts::tr("Imported 1 object from %1").arg(file)
                          : Texts::tr("Imported %1 objects from %2").arg(objects).arg(file),
                      notes);
}

QString with_notes(const QString& done, const QStringList& notes) {
    if (notes.isEmpty()) {
        return done;
    }
    QStringList quoted = notes.first(std::min(notes.size(), kQuotedNotes));
    if (notes.size() > kQuotedNotes) {
        quoted.append(Texts::tr("and %1 more in the Command log").arg(notes.size() - kQuotedNotes));
    }
    return done + Texts::tr(" (%1)").arg(quoted.join(QStringLiteral("; ")));
}

}  // namespace lilivy::ui
