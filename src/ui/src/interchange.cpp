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
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/print.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/file_path.hpp"

namespace lilivy::ui {
namespace {

enum class FileKind : std::uint8_t { Step, Stl };

QString tr(const char* text) {
    return QCoreApplication::translate("lilivy::ui::interchange", text);
}

/// The kind of file `path` names, by its extension, or the reason it names
/// none the application reads and writes.
std::expected<FileKind, QString> kind_of(const QString& path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == u"step" || suffix == u"stp") {
        return FileKind::Step;
    }
    if (suffix == u"stl") {
        return FileKind::Stl;
    }
    return std::unexpected{
        tr("%1: choose a .step, .stp or .stl file").arg(QFileInfo(path).fileName())};
}

QString reason(const geometry::GeometryError& error) {
    return QString::fromStdString(error.message);
}

/// Why nothing can be added to the existing layer `id`, naming it, if it is
/// locked: the model would refuse the import with a reason naming no layer.
std::optional<QString> locked(const core::LayerTable& layers, core::LayerId id) {
    const auto layer = layers.layer(id);
    if (!layer || !layer->get().locked) {
        return std::nullopt;
    }
    return tr("Layer %1 is locked: unlock it to import onto it")
        .arg(QString::fromStdString(layer->get().name));
}

/// The edit that adds `objects` to `document`, each on the layer its file
/// names: an existing layer of that exact name, or one added first, in the
/// group, in the colour of its first object.
std::expected<geometry::Edit, QString> add_all(const geometry::Document& document,
                                               std::vector<geometry::ImportedObject> objects) {
    const core::LayerTable& layers = document.layers();
    // The ids the layers the group adds will get: handed out in order, the
    // first being the table's next (`LayerTable::next_id`).
    std::uint32_t next = layers.next_id().value();
    std::vector<std::pair<std::string, core::LayerId>> added;
    std::vector<geometry::Edit> parts;
    std::vector<core::LayerId> placed;
    placed.reserve(objects.size());
    for (const geometry::ImportedObject& object : objects) {
        if (const auto existing = layers.id_of(object.layer)) {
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
    for (std::size_t index = 0; index < objects.size(); ++index) {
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

}  // namespace

std::expected<Import, QString> import_file(const geometry::Document& document,
                                           const QString& path) {
    const auto kind = kind_of(path);
    if (!kind) {
        return std::unexpected{kind.error()};
    }
    if (*kind == FileKind::Stl) {
        if (auto refusal = locked(document.layers(), document.layers().current())) {
            return std::unexpected{*std::move(refusal)};
        }
        const auto shape = geometry::import_stl(to_path(path));
        if (!shape) {
            return std::unexpected{reason(shape.error())};
        }
        auto addition =
            geometry::Edit::add_object(QFileInfo(path).completeBaseName().toStdString(),
                                       document.layers().current(), *shape, kDisplayDeflection);
        if (!addition) {
            return std::unexpected{reason(addition.error())};
        }
        return Import{.edit = *std::move(addition), .objects = 1};
    }
    auto objects = geometry::import_step(to_path(path));
    if (!objects) {
        return std::unexpected{reason(objects.error())};
    }
    const std::size_t count = objects->size();
    auto edit = add_all(document, *std::move(objects));
    if (!edit) {
        return std::unexpected{edit.error()};
    }
    return Import{.edit = *std::move(edit), .objects = count};
}

std::expected<void, QString> export_file(const geometry::Document& document,
                                         std::span<const geometry::ObjectId> ids,
                                         const QString& path) {
    const auto kind = kind_of(path);
    if (!kind) {
        return std::unexpected{kind.error()};
    }
    if (ids.empty()) {
        return std::unexpected{tr("Nothing to export")};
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

std::expected<PrintOrder, QString> print_order(const geometry::Document& document,
                                               std::span<const geometry::ObjectId> ids,
                                               PrintScope scope, const QString& path) {
    if (QFileInfo(path).suffix().toLower() != u"stl") {
        return std::unexpected{
            tr("%1: choose a .stl file to print").arg(QFileInfo(path).fileName())};
    }
    if (ids.empty()) {
        return std::unexpected{tr("Nothing to print")};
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
                tr("'%1' is not a solid: only closed solids can be printed").arg(name)};
        }
        if (const auto* metal = std::get_if<core::Metal>(&found.role)) {
            const auto designed = geometry::volume(found.shape);
            if (!designed) {
                return std::unexpected{reason(designed.error())};
            }
            ++print.metal_objects;
            print.metal_grams += core::casting_weight(*designed, metal->alloy).value();
        }
        order.ids.push_back(id);
        order.names.append(tr("%1: %2").arg(order.ids.size()).arg(name));
    }
    if (order.ids.empty()) {
        return std::unexpected{
            tr("Nothing to print: no object is a solid, gems aside (they are set, not printed)")};
    }
    return order;
}

std::expected<PrintExport, geometry::GeometryError> print_shapes(
    std::span<const geometry::Shape> shapes, const PrintOrder& order, const QString& path,
    const geometry::PrintOptions& options, const geometry::Interrupt& interrupt) {
    auto report = geometry::export_print_stl(to_path(path), shapes, options, interrupt);
    if (!report) {
        geometry::GeometryError error = report.error();
        if (error.kind != geometry::GeometryErrorKind::Cancelled && shapes.size() > 1) {
            error.message += tr(" (%1)").arg(order.names.join(QStringLiteral(", "))).toStdString();
        }
        return std::unexpected{std::move(error)};
    }
    PrintExport print = order.tally;
    print.report = *report;
    print.shrinkage = options.shrinkage;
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
    lines.append(
        report.solids == 1
            ? tr("1 solid, %1 triangles").arg(count(report.triangles))
            : tr("%1 solids, %2 triangles").arg(count(report.solids), count(report.triangles)));
    lines.append(tr("Volume: %1 mm³").arg(locale.toString(report.volume, 'f', kVolumeDecimals)));
    const core::Aabb& box = report.bounds;
    lines.append(tr("Size: %1 × %2 × %3 mm")
                     .arg(locale.toString(box.max.x - box.min.x, 'f', kSizeDecimals),
                          locale.toString(box.max.y - box.min.y, 'f', kSizeDecimals),
                          locale.toString(box.max.z - box.min.z, 'f', kSizeDecimals)));
    lines.append(
        print.metal_objects == 0
            ? tr("No object is metal: no weight")
            : tr("Metal: %1 g cast").arg(locale.toString(print.metal_grams, 'f', kWeightDecimals)));
    if (print.shrinkage > 0.0) {
        lines.append(tr("Scaled by %1 for %2 % shrinkage")
                         .arg(locale.toString(report.scale, 'f', kScaleDecimals),
                              locale.toString(print.shrinkage * kPercent, 'g')));
    }
    if (print.gems_left_out == 1) {
        lines.append(tr("1 gem left out: stones are set, not printed"));
    } else if (print.gems_left_out > 1) {
        lines.append(
            tr("%1 gems left out: stones are set, not printed").arg(count(print.gems_left_out)));
    }
    if (print.others_left_out == 1) {
        lines.append(tr("1 object that is not a solid left out"));
    } else if (print.others_left_out > 1) {
        lines.append(
            tr("%1 objects that are not solids left out").arg(count(print.others_left_out)));
    }
    return lines.join(u'\n');
}

}  // namespace lilivy::ui
