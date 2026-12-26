// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/standard_layers.hpp"

#include <QCoreApplication>
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/ui/language.hpp"
#include "lilivy/ui/layer_colours.hpp"

namespace lilivy::ui {
namespace {

constexpr const char* kContext = "lilivy::ui::Layers";

struct Row {
    StandardLayer layer;
    const char* name;  ///< In English, marked for translation.
    core::Rgb colour;
};

/// In the order of `StandardLayer`. The English names are those of
/// `core::LayerTable` and of `layer_colours.hpp`, which a test holds them to.
constexpr std::array kRows{
    Row{.layer = StandardLayer::Default,
        .name = QT_TRANSLATE_NOOP("lilivy::ui::Layers", "Default"),
        .colour = core::LayerTable::kDefaultColour},
    Row{.layer = StandardLayer::Gems,
        .name = QT_TRANSLATE_NOOP("lilivy::ui::Layers", "Gems"),
        .colour = kGemsLayerColour},
    Row{.layer = StandardLayer::Cutters,
        .name = QT_TRANSLATE_NOOP("lilivy::ui::Layers", "Cutters"),
        .colour = kCuttersLayerColour},
    Row{.layer = StandardLayer::Settings,
        .name = QT_TRANSLATE_NOOP("lilivy::ui::Layers", "Settings"),
        .colour = kSettingsLayerColour},
};

const Row& row(StandardLayer layer) { return kRows.at(static_cast<std::size_t>(layer)); }

/// The names of each layer in every language, English first, in the order of
/// `kRows`. The translations are read the first time they are needed.
const std::vector<std::vector<std::string>>& every_name() {
    static const auto names = [] {
        std::array<const char*, kRows.size()> english{};
        std::ranges::transform(kRows, english.begin(), &Row::name);
        std::vector<std::vector<std::string>> all;
        for (const QStringList& in_all : in_every_language(kContext, english)) {
            std::vector<std::string> of_one;
            std::ranges::transform(in_all, std::back_inserter(of_one), &QString::toStdString);
            all.push_back(std::move(of_one));
        }
        return all;
    }();
    return names;
}

}  // namespace

std::string standard_layer_name(StandardLayer layer) {
    return QCoreApplication::translate(kContext, row(layer).name).toStdString();
}

std::optional<StandardLayer> standard_layer_named(std::string_view name) {
    const std::span layers{kStandardLayers};
    const auto named = std::ranges::find_if(layers, [name](StandardLayer layer) {
        return std::ranges::contains(every_name().at(static_cast<std::size_t>(layer)), name);
    });
    return named == layers.end() ? std::nullopt : std::optional{*named};
}

std::optional<core::LayerId> known_layer(const core::LayerTable& layers, StandardLayer layer) {
    if (const auto found = layers.id_of(standard_layer_name(layer))) {
        return found;
    }
    const std::vector<std::string>& names = every_name().at(static_cast<std::size_t>(layer));
    const auto name = std::ranges::find_if(
        names, [&layers](const std::string& each) { return layers.id_of(each).has_value(); });
    return name == names.end() ? std::nullopt : layers.id_of(*name);
}

geometry::Edit add_standard_layer(StandardLayer layer) {
    return geometry::Edit::add_layer(standard_layer_name(layer), row(layer).colour);
}

geometry::Document new_document() {
    geometry::Document document;
    if (!document.push(geometry::Edit::rename_layer(core::LayerTable::kDefaultLayer,
                                                    standard_layer_name(StandardLayer::Default)))) {
        qFatal("The first layer of a new design cannot be named");
    }
    document.clear_history();
    document.mark_clean();
    return document;
}

}  // namespace lilivy::ui
