// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include "lilivy/core/alloy.hpp"

namespace lilivy::ui {

/// What a person calls `alloy` ("18k yellow gold"), translated in the
/// context `lilivy::ui::Alloys`. The command line and the file use its key
/// (`core::facts(alloy).key`), which is never translated.
[[nodiscard]] QString alloy_title(core::Alloy alloy);

}  // namespace lilivy::ui
