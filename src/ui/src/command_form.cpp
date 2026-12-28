// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/command_form.hpp"

#include <QByteArrayView>
#include <QChar>
#include <QCoreApplication>
#include <QString>
#include <QtGlobal>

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

#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"

namespace lilivy::ui {
namespace {

QString qstring(std::string_view text) { return QString::fromUtf8(QByteArrayView(text)); }

/// What `values` holds for the field `key`; empty if nothing.
std::string value_at(const FormValues& values, std::string_view key) {
    const auto found = values.find(key);
    return found == values.end() ? std::string{} : found->second.toStdString();
}

QString scale_title(core::RingScale scale) {
    switch (scale) {
        case core::RingScale::Us:
            return form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "US"));
        case core::RingScale::Uk:
            return form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "UK"));
        case core::RingScale::Iso:
            return form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "ISO (mm)"));
        case core::RingScale::Jp:
            return form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Japan"));
    }
    std::unreachable();
}

QString profile_title(core::ProfileKind kind) {
    switch (kind) {
        case core::ProfileKind::HalfRound:
            return form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Half round"));
        case core::ProfileKind::ComfortFit:
            return form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Comfort fit"));
        case core::ProfileKind::Flat:
            return form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Flat"));
        case core::ProfileKind::FlatComfort:
            return form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Flat, comfort fit"));
        case core::ProfileKind::KnifeEdge:
            return form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Knife edge"));
        case core::ProfileKind::Court:
            return form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Court"));
    }
    std::unreachable();
}

std::vector<FormChoice> scale_choices(const FormValues& /*values*/) {
    std::vector<FormChoice> choices;
    choices.reserve(core::kRingScales.size());
    std::ranges::transform(
        core::kRingScales, std::back_inserter(choices), [](core::RingScale scale) -> FormChoice {
            return {.word = qstring(core::ring_scale_key(scale)), .title = scale_title(scale)};
        });
    return choices;
}

/// The scale the field `scale` of `values` names, if it names one.
std::optional<core::RingScale> scale_in(const FormValues& values) {
    const std::string word = value_at(values, "scale");
    // An index rather than the iterator itself, which MSVC, clang-tidy and
    // cppcheck each want written another way.
    const auto index = static_cast<std::size_t>(
        std::ranges::distance(core::kRingScales.begin(),
                              std::ranges::find(core::kRingScales, word, core::ring_scale_key)));
    if (index >= core::kRingScales.size()) {
        return std::nullopt;
    }
    return core::kRingScales.at(index);
}

std::vector<FormChoice> size_choices(const FormValues& values) {
    std::vector<FormChoice> choices;
    if (const std::optional<core::RingScale> scale = scale_in(values)) {
        std::ranges::transform(core::ring_sizes(*scale), std::back_inserter(choices),
                               [](const std::string& size) -> FormChoice {
                                   return {.word = qstring(size), .title = qstring(size)};
                               });
    }
    return choices;
}

/// The size in the scale of `after` of the ring `before` says: a jeweller who
/// changes the scale still means that ring.
QString same_ring(const FormValues& before, const FormValues& after) {
    const std::optional<core::RingScale> from = scale_in(before);
    const std::optional<core::RingScale> to = scale_in(after);
    if (!from || !to) {
        return {};
    }
    return qstring(core::convert_ring_size(*from, value_at(before, "size"), *to).value_or(""));
}

std::vector<FormChoice> profile_choices(const FormValues& /*values*/) {
    std::vector<FormChoice> choices;
    choices.reserve(core::kProfileKinds.size());
    std::ranges::transform(
        core::kProfileKinds, std::back_inserter(choices), [](core::ProfileKind kind) -> FormChoice {
            return {.word = qstring(core::profile_key(kind)), .title = profile_title(kind)};
        });
    return choices;
}

constexpr FormRange kWidths{.least = core::kProfileWidths.least, .most = core::kProfileWidths.most};
constexpr FormRange kThicknesses{.least = core::kProfileThicknesses.least,
                                 .most = core::kProfileThicknesses.most};

constexpr FormField kScale{.key = "scale",
                           .title = QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Scale"),
                           .kind = FieldKind::Choice,
                           .first = "us",
                           .choices = scale_choices};
constexpr FormField kSize{.key = "size",
                          .title = QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Ring size"),
                          .kind = FieldKind::Choice,
                          .first = "7",
                          .choices = size_choices,
                          .nearest = same_ring};
constexpr FormField kProfile{.key = "kind",
                             .title = QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Profile"),
                             .kind = FieldKind::Choice,
                             .first = "comfort",
                             .choices = profile_choices};
constexpr FormField kWidth{.key = "width",
                           .title = QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Width"),
                           .kind = FieldKind::Length,
                           .first = "3",
                           .range = kWidths};
constexpr FormField kThickness{.key = "thickness",
                               .title = QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Thickness"),
                               .kind = FieldKind::Length,
                               .first = "1.8",
                               .range = kThicknesses};
constexpr FormField kTopWidth{
    .key = "top width",
    .title = QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Top width"),
    .kind = FieldKind::Length,
    .first = "2",
    .range = kWidths,
    .optional = true,
    .tick = QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Different at the top")};
constexpr FormField kTopThickness{
    .key = "top thickness",
    .title = QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Top thickness"),
    .kind = FieldKind::Length,
    .first = "1.6",
    .range = kThicknesses,
    .optional = true};

constexpr std::array kShankFields{kScale,     kSize,     kProfile,     kWidth,
                                  kThickness, kTopWidth, kTopThickness};
constexpr std::array kRailFields{kScale, kSize};
constexpr std::array kProfileFields{kProfile, kWidth, kThickness};

constexpr std::array kForms{CommandForm{.command = "ring shank", .fields = kShankFields},
                            CommandForm{.command = "ring rail", .fields = kRailFields},
                            CommandForm{.command = "ring profile", .fields = kProfileFields}};

}  // namespace

const CommandForm* form_of(std::string_view command) {
    const std::span<const CommandForm> forms = command_forms();
    const auto found = std::ranges::find(forms, command, &CommandForm::command);
    return found == forms.end() ? nullptr : &*found;
}

std::span<const CommandForm> command_forms() { return kForms; }

QString form_text(const char* text) {
    return QCoreApplication::translate("lilivy::ui::CommandForm", text);
}

QString compose_line(const CommandForm& form, const FormValues& values) {
    QString line = qstring(form.command);
    for (const FormField& field : form.fields) {
        const auto given = values.find(field.key);
        if (given == values.end()) {
            break;
        }
        const QString& word = given->second;
        const bool spaced =
            std::ranges::any_of(word, [](QChar character) { return character.isSpace(); });
        line += u' ' + (spaced || word.isEmpty() ? u'"' + word + u'"' : word);
    }
    return line;
}

}  // namespace lilivy::ui
