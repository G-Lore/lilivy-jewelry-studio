// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <cstddef>
#include <expected>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/render/scene.hpp"
#include "lilivy/ui/studio_settings.hpp"

namespace lilivy::ui {

/// One object of a render, and what it is shown as.
struct RenderPart {
    geometry::ObjectId id;
    std::variant<render::MetalSurface, render::GemSurface> surface;
    /// A faceted stone, whose mesh goes to the renderer without normals so
    /// that every facet is flat (`render::RenderObject`); a cabochon's dome
    /// is not.
    bool faceted;
};

/// What a render shows of the document, read on the UI thread before its job
/// starts.
struct RenderOrder {
    std::vector<RenderPart> parts;  ///< In the model's order.
    /// How many of `parts` are plain, neither metal nor gem: they are shown
    /// in `plain_metal`.
    std::size_t plain = 0;
    core::Alloy plain_metal;
    /// The objects shown in the views and left out of the render, since they
    /// have no surface: curves.
    std::size_t without_surface = 0;
};

/// What a render of `document` shows: every object on a visible layer that
/// has faces, metal in its alloy, gems in their material, and plain ones in
/// `settings.metal`, or without it the alloy most of the metal objects among
/// them are cast in (of two as many, the one met first), or 18k yellow gold
/// if none is metal. Why nothing can be rendered, in words for the user, if
/// no such object is there.
[[nodiscard]] std::expected<RenderOrder, QString> render_order(const geometry::Document& document,
                                                               const StudioSettings& settings);

/// What `order` shows, in a line for a person: how many objects, how many of
/// them plain and the metal those are shown in, and how many are left out.
[[nodiscard]] QString render_summary(const RenderOrder& order);

}  // namespace lilivy::ui
