// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/placement.hpp"

#include <QString>

#include <algorithm>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "lilivy/core/mesh.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/transform.hpp"
#include "lilivy/ui/document_controller.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

void merge(std::optional<core::Aabb>& into, const std::optional<core::Aabb>& box) noexcept {
    if (!box) {
        return;
    }
    if (!into) {
        into = box;
        return;
    }
    into->min = {.x = std::min(into->min.x, box->min.x),
                 .y = std::min(into->min.y, box->min.y),
                 .z = std::min(into->min.z, box->min.z)};
    into->max = {.x = std::max(into->max.x, box->max.x),
                 .y = std::max(into->max.y, box->max.y),
                 .z = std::max(into->max.z, box->max.z)};
}

}  // namespace

std::optional<core::Aabb> bounds_of(const geometry::Model& model,
                                    std::span<const geometry::ObjectId> ids) {
    std::optional<core::Aabb> result;
    for (const geometry::ObjectId id : ids) {
        if (const auto object = model.object(id)) {
            merge(result, core::bounds(object->get().mesh));
            merge(result, core::bounds(object->get().edges));
        }
    }
    return result;
}

core::Point3 centre_of(const core::Aabb& box) noexcept {
    return {.x = (box.min.x + box.max.x) / 2,
            .y = (box.min.y + box.max.y) / 2,
            .z = (box.min.z + box.max.z) / 2};
}

std::expected<geometry::Edit, QString> placement_edit(const geometry::Model& model,
                                                      std::span<const geometry::ObjectId> ids,
                                                      const core::Transform& placement) {
    std::vector<geometry::Edit> parts;
    parts.reserve(ids.size());
    for (const geometry::ObjectId id : ids) {
        const auto object = model.object(id);
        if (!object) {
            return std::unexpected{u"An object to place is not in the document"_s};
        }
        auto edit = geometry::transform(object->get().shape, placement)
                        .and_then([id](const geometry::Shape& placed) {
                            return geometry::Edit::replace_shape(id, placed, kDisplayDeflection);
                        });
        if (!edit) {
            return std::unexpected{QString::fromStdString(edit.error().message)};
        }
        parts.push_back(*std::move(edit));
    }
    return geometry::Edit::group(std::move(parts));
}

}  // namespace lilivy::ui
