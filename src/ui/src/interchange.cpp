// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/interchange.hpp"

#include <QCoreApplication>
#include <QFileInfo>
#include <QString>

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
#include <vector>

#include "lilivy/core/layer.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/document_controller.hpp"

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

std::filesystem::path to_path(const QString& path) {
    return std::filesystem::path{path.toStdU16String()};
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

}  // namespace lilivy::ui
