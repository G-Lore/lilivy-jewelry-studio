// SPDX-License-Identifier: GPL-3.0-or-later
// The ring commands of the command panel: `ring rail`, `ring profile` and
// `ring shank`, and how they read a ring size and a profile.

#include <QString>
#include <QStringList>
#include <QtGlobal>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "command_panel_internal.hpp"
#include "lilivy/core/command_line.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/ring.hpp"
#include "lilivy/ui/command_panel.hpp"

namespace lilivy::ui {

namespace {

using core::Millimetres;
using core::ParsedCommand;
using detail::argument_at;
using detail::length_at;
using namespace Qt::StringLiterals;

/// The decimals a ring's diameter and circumference are told in.
constexpr int kMillimetreDigits = 2;

/// What a scale's sizes look like, for a message that refuses one: words
/// marked for translation, in the panel's context.
struct ScaleHelp {
    std::string_view key;
    const char* example;
    const char* range;
};

constexpr std::array kScales{
    ScaleHelp{.key = "us",
              .example = QT_TRANSLATE_NOOP("lilivy::ui::CommandPanel", "7 or 7.25"),
              .range = QT_TRANSLATE_NOOP("lilivy::ui::CommandPanel", "0 to 16")},
    ScaleHelp{.key = "uk",
              .example = QT_TRANSLATE_NOOP("lilivy::ui::CommandPanel", "N or N1/2"),
              .range = QT_TRANSLATE_NOOP("lilivy::ui::CommandPanel", "A to Z1/2")},
    ScaleHelp{.key = "iso",
              .example = QT_TRANSLATE_NOOP("lilivy::ui::CommandPanel", "54"),
              .range = QT_TRANSLATE_NOOP("lilivy::ui::CommandPanel", "36 to 80")},
    ScaleHelp{.key = "jp",
              .example = QT_TRANSLATE_NOOP("lilivy::ui::CommandPanel", "14"),
              .range = QT_TRANSLATE_NOOP("lilivy::ui::CommandPanel", "1 to 30")},
};

/// The help for the scale `typed` names, in either case, if it is one.
std::optional<ScaleHelp> scale_help(const std::string& typed) {
    const QString lower = QString::fromStdString(typed).toLower();
    // An index rather than the iterator itself, which MSVC, clang-tidy and
    // cppcheck each want written another way.
    const auto index = static_cast<std::size_t>(std::ranges::distance(
        kScales.begin(), std::ranges::find_if(kScales, [&lower](const ScaleHelp& scale) {
            return lower ==
                   QString::fromUtf8(scale.key.data(), static_cast<qsizetype>(scale.key.size()));
        })));
    if (index >= kScales.size()) {
        return std::nullopt;
    }
    return kScales.at(index);
}

/// The size as the line typed it, its scale in capitals: `US 7`, `UK N1/2`.
QString size_title(const ParsedCommand& command, std::size_t index) {
    return QString::fromStdString(argument_at<std::string>(command, index)).toUpper() + u' ' +
           QString::fromStdString(argument_at<std::string>(command, index + 1));
}

QString kind_title(core::ProfileKind kind) {
    const std::string_view key = core::profile_key(kind);
    return QString::fromUtf8(key.data(), static_cast<qsizetype>(key.size()));
}

/// `width × thickness mm`.
QString band_title(Millimetres width, Millimetres thickness) {
    return CommandPanel::tr("%1 × %2 mm").arg(width.value()).arg(thickness.value());
}

}  // namespace

std::optional<core::RingSize> CommandPanel::ring_size_at(const ParsedCommand& command,
                                                         std::size_t index) {
    const std::string scale = argument_at<std::string>(command, index);
    const std::string value = argument_at<std::string>(command, index + 1);
    const auto size = core::parse_ring_size(scale, value);
    if (size) {
        return *size;
    }
    const std::optional<ScaleHelp> help = scale_help(scale);
    if (!help || size.error() == core::RingSizeError::UnknownScale) {
        report_error(command.arguments.at(index).column,
                     tr("No ring size scale is named '%1'; type us, uk, iso or jp")
                         .arg(QString::fromStdString(scale)));
        return std::nullopt;
    }
    const std::size_t column = command.arguments.at(index + 1).column;
    switch (size.error()) {
        case core::RingSizeError::OutOfRange:
            report_error(column,
                         tr("%1 sizes run from %2")
                             .arg(QString::fromUtf8(help->key.data(),
                                                    static_cast<qsizetype>(help->key.size()))
                                      .toUpper(),
                                  tr(help->range)));
            break;
        case core::RingSizeError::NotOnScale:
            report_error(column, tr("Japanese sizes are whole numbers, such as 14"));
            break;
        case core::RingSizeError::NotFinite:
        case core::RingSizeError::Malformed:
        case core::RingSizeError::UnknownScale:
            report_error(column,
                         tr("'%1' is no %2 size; type one such as %3")
                             .arg(QString::fromStdString(value),
                                  QString::fromUtf8(help->key.data(),
                                                    static_cast<qsizetype>(help->key.size()))
                                      .toUpper(),
                                  tr(help->example)));
            break;
    }
    return std::nullopt;
}

std::optional<core::ProfileKind> CommandPanel::profile_kind_at(const ParsedCommand& command,
                                                               std::size_t index) {
    const std::string typed = argument_at<std::string>(command, index);
    const auto kind = core::parse_profile_kind(typed);
    if (kind) {
        return *kind;
    }
    QStringList keys;
    for (const core::ProfileKind each : core::kProfileKinds) {
        keys.append(kind_title(each));
    }
    report_error(command.arguments.at(index).column,
                 tr("No profile is named '%1'; type one of %2")
                     .arg(QString::fromStdString(typed), keys.join(u", "_s)));
    return std::nullopt;
}

std::optional<core::ProfileOutline> CommandPanel::profile_of(core::ProfileKind kind,
                                                             Millimetres width,
                                                             std::size_t width_column,
                                                             Millimetres thickness,
                                                             std::size_t thickness_column) {
    const auto outline = core::profile_outline(kind, width, thickness);
    if (outline) {
        return *outline;
    }
    // The width is at fault if it is out of its range or not a number;
    // else the thickness is (`profile_outline` never refuses a kind).
    const bool width_at_fault =
        outline.error() == core::ProfileError::WidthOutOfRange ||
        (outline.error() == core::ProfileError::NotFinite && !std::isfinite(width.value()));
    if (width_at_fault) {
        report_error(width_column, tr("A band is %1 to %2 mm wide")
                                       .arg(core::kProfileWidths.least)
                                       .arg(core::kProfileWidths.most));
    } else {
        report_error(thickness_column,
                     tr("A band is %1 to %2 mm thick, and at most twice as thick as it is wide")
                         .arg(core::kProfileThicknesses.least)
                         .arg(core::kProfileThicknesses.most));
    }
    return std::nullopt;
}

void CommandPanel::run_ring_rail(const ParsedCommand& command) {
    const std::optional<core::RingSize> size = ring_size_at(command, 0);
    if (!size) {
        return;
    }
    add_shape(tr("Ring rail"), geometry::make_ring_rail(*size),
              tr("Added the rail of %1: %2 mm across, %3 mm round")
                  .arg(size_title(command, 0))
                  .arg(size->diameter().value(), 0, 'f', kMillimetreDigits)
                  .arg(size->circumference().value(), 0, 'f', kMillimetreDigits));
}

void CommandPanel::run_ring_profile(const ParsedCommand& command) {
    const std::optional<core::ProfileKind> kind = profile_kind_at(command, 0);
    if (!kind) {
        return;
    }
    const Millimetres width = length_at(command, 1);
    const Millimetres thickness = length_at(command, 2);
    const std::optional<core::ProfileOutline> outline = profile_of(
        *kind, width, command.arguments.at(1).column, thickness, command.arguments.at(2).column);
    if (!outline) {
        return;
    }
    // At the origin, across the finger along Y and out from it down −Z:
    // where a profile stands at the bottom of a ring, raised to the origin.
    const auto frame = core::Frame::make(core::Point3{.x = 0.0, .y = 0.0, .z = 0.0},
                                         core::Vector3{.x = -1.0, .y = 0.0, .z = 0.0},
                                         core::Vector3{.x = 0.0, .y = 1.0, .z = 0.0});
    if (!frame) {
        return;  // A fixed frame, which `make` takes.
    }
    add_shape(tr("Profile"), geometry::make_profile(*outline, *frame),
              tr("Added a %1 profile, %2").arg(kind_title(*kind), band_title(width, thickness)));
}

void CommandPanel::run_ring_shank(const ParsedCommand& command) {
    const std::optional<core::RingSize> size = ring_size_at(command, 0);
    if (!size) {
        return;
    }
    const std::optional<core::ProfileKind> kind = profile_kind_at(command, 2);
    if (!kind) {
        return;
    }
    constexpr std::size_t kWidth = 3;
    constexpr std::size_t kThickness = 4;
    constexpr std::size_t kTopWidth = 5;
    constexpr std::size_t kTopThickness = 6;
    const auto column = [&command](std::size_t index) {
        return command.arguments.at(index).column;
    };
    const Millimetres width = length_at(command, kWidth);
    const Millimetres thickness = length_at(command, kThickness);
    const std::optional<core::ProfileOutline> bottom =
        profile_of(*kind, width, column(kWidth), thickness, column(kThickness));
    if (!bottom) {
        return;
    }
    // The top's width and thickness, the bottom's unless typed. A top
    // thickness not typed is refused under the top width, which made it
    // wrong: the bottom's own thickness was fine.
    const std::size_t typed = command.arguments.size();
    std::optional<core::ProfileOutline> top = bottom;
    Millimetres top_width = width;
    Millimetres top_thickness = thickness;
    if (typed > kTopWidth) {
        top_width = length_at(command, kTopWidth);
        const std::size_t thickness_at = typed > kTopThickness ? kTopThickness : kTopWidth;
        if (typed > kTopThickness) {
            top_thickness = length_at(command, kTopThickness);
        }
        top = profile_of(*kind, top_width, column(kTopWidth), top_thickness, column(thickness_at));
        if (!top) {
            return;
        }
    }
    const QString band = *bottom == *top ? band_title(width, thickness)
                                         : tr("%1 at the bottom, %2 at the top")
                                               .arg(band_title(width, thickness),
                                                    band_title(top_width, top_thickness));
    add_shape(tr("Shank"), geometry::make_shank(*size, *bottom, *top),
              tr("Added a %1 %2 shank, %3").arg(size_title(command, 0), kind_title(*kind), band));
}

}  // namespace lilivy::ui
