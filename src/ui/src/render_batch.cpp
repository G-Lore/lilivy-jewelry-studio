// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/render_batch.hpp"

#include <QChar>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QtTypes>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <numbers>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/ui/studio_settings.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

constexpr float kFullTurn = std::numbers::pi_v<float> * 2.0F;
/// The digits of a turntable's numbers, so that its files sort in order.
constexpr int kDigits = 3;
constexpr int kDecimal = 10;

QString views_key() { return u"render/batch-views"_s; }
QString metals_key() { return u"render/batch-metals"_s; }
QString frames_key() { return u"render/batch-frames"_s; }
QString folder_key() { return u"render/batch-folder"_s; }

QString word_of(core::StandardView view) {
    StudioSettings settings = default_studio_settings();
    settings.view = view;
    return studio_word(settings, StudioChoice::View);
}

QString word_of(const std::optional<core::Alloy>& metal) {
    StudioSettings settings = default_studio_settings();
    settings.metal = metal;
    return studio_word(settings, StudioChoice::Metal);
}

/// What `take` makes of each word kept under `key` that names a `choice`, once
/// each; `otherwise` if nothing was ever kept there.
template <typename Value, typename Take>
std::vector<Value> kept_list(const QString& key, StudioChoice choice,
                             const std::vector<Value>& otherwise, const Take& take) {
    const QSettings kept;
    if (!kept.contains(key)) {
        return otherwise;
    }
    std::vector<Value> values;
    const QStringList words = kept.value(key).toString().split(u' ', Qt::SkipEmptyParts);
    for (const QString& word : words) {
        StudioSettings read = default_studio_settings();
        if (take_word(read, word) == choice && !std::ranges::contains(values, take(read))) {
            values.push_back(take(read));
        }
    }
    return values;
}

template <typename Value>
QString joined(const std::vector<Value>& values) {
    QStringList words;
    std::ranges::transform(values, std::back_inserter(words),
                           [](const Value& value) { return word_of(value); });
    return words.join(u' ');
}

}  // namespace

std::vector<BatchPicture> batch_pictures(BatchKind kind, const BatchSettings& settings,
                                         core::StandardView turned, const QString& design) {
    std::vector<BatchPicture> pictures;
    if (kind == BatchKind::Turntable) {
        const std::size_t frames = std::clamp(settings.frames, kMinFrames, kMaxFrames);
        pictures.reserve(frames);
        for (std::size_t frame = 0; frame < frames; ++frame) {
            const QString number = u"%1"_s.arg(frame + 1, kDigits, kDecimal, QChar(u'0'));
            pictures.push_back(
                {.file = u"%1-turntable-%2.png"_s.arg(design, number),
                 .view = turned,
                 .metal = std::nullopt,
                 .turn = kFullTurn * static_cast<float>(frame) / static_cast<float>(frames)});
        }
        return pictures;
    }
    pictures.reserve(settings.views.size() * settings.metals.size());
    for (const core::StandardView view : settings.views) {
        for (const std::optional<core::Alloy>& metal : settings.metals) {
            const QString suffix = metal ? u'-' + word_of(metal) : QString();
            pictures.push_back({.file = u"%1-%2%3.png"_s.arg(design, word_of(view), suffix),
                                .view = view,
                                .metal = metal});
        }
    }
    return pictures;
}

QStringList files_there(std::span<const BatchPicture> pictures, const QString& folder) {
    const QDir place(folder);
    QStringList there;
    for (const BatchPicture& picture : pictures) {
        if (QFileInfo::exists(place.filePath(picture.file))) {
            there << picture.file;
        }
    }
    return there;
}

BatchSettings kept_batch_settings() {
    BatchSettings settings;
    settings.views = kept_list(views_key(), StudioChoice::View, settings.views,
                               [](const StudioSettings& read) { return read.view; });
    settings.metals = kept_list(metals_key(), StudioChoice::Metal, settings.metals,
                                [](const StudioSettings& read) { return read.metal; });
    const QSettings kept;
    const qulonglong frames = kept.value(frames_key()).toULongLong();
    if (frames >= kMinFrames && frames <= kMaxFrames) {
        settings.frames = static_cast<std::size_t>(frames);
    }
    settings.folder = kept.value(folder_key()).toString();
    return settings;
}

void keep_batch_settings(const BatchSettings& settings) {
    QSettings kept;
    kept.setValue(views_key(), joined(settings.views));
    kept.setValue(metals_key(), joined(settings.metals));
    kept.setValue(frames_key(), static_cast<qulonglong>(settings.frames));
    kept.setValue(folder_key(), settings.folder);
}

}  // namespace lilivy::ui
