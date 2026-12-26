// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <string>

#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"

namespace lilivy::ui {

/// What a person calls `cut` ("Round"), translated in the context
/// `lilivy::ui::Gems`. The command line and the file use its key
/// (`core::facts(cut).key`), which is never translated.
[[nodiscard]] QString cut_title(core::Cut cut);

/// What a person calls `material` ("Cubic zirconia"), translated in the
/// context `lilivy::ui::Gems`.
[[nodiscard]] QString gem_material_title(core::GemMaterial material);

/// The name a new gem object takes: its cut, size and material, in the
/// language in use, as every new object's name is (ADR031): "Round 1.50 mm
/// Diamond", "Oval 7.00 x 5.00 mm Ruby". From then on it belongs to the
/// document, and stays as it is in any language.
[[nodiscard]] std::string gem_object_name(const core::Gem& gem);

}  // namespace lilivy::ui
