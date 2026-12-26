// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/render_order.hpp"

#include <QCoreApplication>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/render/scene.hpp"
#include "lilivy/ui/alloy_title.hpp"
#include "lilivy/ui/studio_settings.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// What plain solids are shown in when nothing in the design is metal.
constexpr core::Alloy kFirstMetal = core::Alloy::Gold18kYellow;

/// What this file says to the user, in the context of the studio.
struct Texts {
    Q_DECLARE_TR_FUNCTIONS(lilivy::ui::Studio)
};

/// How many objects are cast in one alloy.
struct Cast {
    core::Alloy alloy;
    std::size_t objects;
};

/// The alloy most of `casts` are in, the first of those as many.
core::Alloy most_used(const std::vector<Cast>& casts) {
    const auto most = std::ranges::max_element(casts, {}, &Cast::objects);
    return most == casts.end() ? kFirstMetal : most->alloy;
}

}  // namespace

std::expected<RenderOrder, QString> render_order(const geometry::Document& document,
                                                 const StudioSettings& settings) {
    RenderOrder order{.parts = {}, .plain_metal = kFirstMetal};
    std::vector<Cast> casts;
    std::vector<std::size_t> plain;  // Their places in `order.parts`.
    for (const geometry::DisplayItem& item : document.model().visible_items(document.layers())) {
        const auto object = document.model().object(item.id);
        if (!object) {
            continue;  // The model has just named it.
        }
        // The display mesh has a triangle for every shape that has a face.
        if (item.mesh.get().triangles.empty()) {
            ++order.without_surface;
            continue;
        }
        const core::ObjectRole& role = object->get().role;
        RenderPart part{
            .id = item.id, .surface = render::MetalSurface{kFirstMetal}, .faceted = false};
        if (const auto* gem = std::get_if<core::Gem>(&role)) {
            part.surface = render::GemSurface{gem->material()};
            part.faceted = core::family(gem->cut()) != core::CutFamily::Cabochon;
        } else if (const auto* metal = std::get_if<core::Metal>(&role)) {
            part.surface = render::MetalSurface{metal->alloy};
            const auto cast = std::ranges::find(casts, metal->alloy, &Cast::alloy);
            if (cast == casts.end()) {
                casts.push_back({.alloy = metal->alloy, .objects = 1});
            } else {
                ++cast->objects;
            }
        } else {
            plain.push_back(order.parts.size());
        }
        order.parts.push_back(part);
    }
    if (order.parts.empty()) {
        return std::unexpected(
            document.model().objects().empty()
                ? Texts::tr("Nothing to render: the document is empty")
                : Texts::tr("Nothing to render: no object on a visible layer has a surface"));
    }
    order.plain = plain.size();
    order.plain_metal = settings.metal.value_or(most_used(casts));
    for (const std::size_t place : plain) {
        order.parts.at(place).surface = render::MetalSurface{order.plain_metal};
    }
    return order;
}

QString render_summary(const RenderOrder& order) {
    QStringList said{order.parts.size() == 1 ? Texts::tr("1 object")
                                             : Texts::tr("%1 objects").arg(order.parts.size())};
    if (order.plain > 0) {
        said << Texts::tr("%1 with no metal of its own, shown in %2")
                    .arg(order.plain)
                    .arg(alloy_title(order.plain_metal));
    }
    if (order.without_surface > 0) {
        said << (order.without_surface == 1
                     ? Texts::tr("1 curve left out")
                     : Texts::tr("%1 curves left out").arg(order.without_surface));
    }
    return said.join(u"; "_s);
}

}  // namespace lilivy::ui
