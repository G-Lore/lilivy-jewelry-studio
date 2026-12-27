// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/studio_settings.hpp"

#include <QByteArrayView>
#include <QCoreApplication>
#include <QSettings>
#include <QString>
#include <QtLogging>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/render/scene.hpp"
#include "lilivy/ui/alloy_title.hpp"
#include "lilivy/ui/language.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// The word for plain solids in the alloy the design uses most.
constexpr QStringView kMostUsed = u"auto";

template <typename Value>
struct Named {
    std::string_view word;
    const char* title = nullptr;
    Value value;
};

constexpr std::array kViews{
    Named{.word = "perspective",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Perspective"),
          .value = core::StandardView::Perspective},
    Named{.word = "top",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Top"),
          .value = core::StandardView::Top},
    Named{.word = "front",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Front"),
          .value = core::StandardView::Front},
    Named{.word = "right",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Right"),
          .value = core::StandardView::Right},
};

constexpr std::array kQualities{
    Named{.word = "draft",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Draft"),
          .value = render::Quality::Draft},
    Named{.word = "good",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Good"),
          .value = render::Quality::Good},
    Named{.word = "final",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Final"),
          .value = render::Quality::Final},
};

constexpr std::array kRigs{
    Named{.word = "white-studio",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "White studio"),
          .value = render::Rig::WhiteStudio},
    Named{.word = "dark-studio",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Dark studio"),
          .value = render::Rig::DarkStudio},
    Named{.word = "soft-daylight",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Soft daylight"),
          .value = render::Rig::SoftDaylight},
};

constexpr std::array kBackdrops{
    Named{.word = "floor",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Seamless floor"),
          .value = render::Backdrop::SeamlessFloor},
    Named{.word = "transparent",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Transparent"),
          .value = render::Backdrop::Transparent},
};

constexpr std::array kFinishes{
    Named{.word = "polished",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Polished"),
          .value = render::Finish::Polished},
    Named{.word = "satin",
          .title = QT_TRANSLATE_NOOP("lilivy::ui::Studio", "Satin"),
          .value = render::Finish::Satin},
};

struct Side {
    std::uint32_t width;
    std::uint32_t height;
};

/// The sizes the dock offers: a screen's shapes and a square, up to nine
/// million pixels.
constexpr std::array kSizes{
    Side{.width = 1080, .height = 1080}, Side{.width = 1600, .height = 1200},
    Side{.width = 1200, .height = 1600}, Side{.width = 1920, .height = 1080},
    Side{.width = 2048, .height = 2048}, Side{.width = 3000, .height = 3000},
};
constexpr Side kFirstSize{.width = 1600, .height = 1200};

QString text(std::string_view word) { return QString::fromUtf8(QByteArrayView(word)); }

template <typename Value, std::size_t Count>
std::vector<StudioOption> options_of(const std::array<Named<Value>, Count>& table) {
    std::vector<StudioOption> options;
    options.reserve(Count);
    std::ranges::transform(table, std::back_inserter(options), [](const Named<Value>& row) {
        return StudioOption{.word = text(row.word),
                            .title = QCoreApplication::translate("lilivy::ui::Studio", row.title)};
    });
    return options;
}

/// The word for `value`, which has a row in `table`.
template <typename Value, std::size_t Count>
QString word_of(const std::array<Named<Value>, Count>& table, Value value) {
    const auto row = std::ranges::find(table, value, &Named<Value>::value);
    return row == table.end() ? QString() : text(row->word);
}

/// Sets `value` to what `word` names in `table`; false if nothing.
template <typename Value, std::size_t Count>
bool take_from(const std::array<Named<Value>, Count>& table, const QString& word, Value& value) {
    const auto row = std::ranges::find_if(
        table, [&word](const Named<Value>& each) { return word == text(each.word); });
    if (row == table.end()) {
        return false;
    }
    value = row->value;
    return true;
}

/// The two sides `word` gives, if it looks like a size (`1600x1200`).
std::optional<Side> sides_of(const QString& word) {
    const qsizetype cross = word.indexOf(u'x');
    if (cross < 0) {
        return std::nullopt;
    }
    bool width_read = false;
    bool height_read = false;
    const Side side{.width = word.first(cross).toUInt(&width_read),
                    .height = word.sliced(cross + 1).toUInt(&height_read)};
    if (!width_read || !height_read) {
        return std::nullopt;
    }
    return side;
}

QString size_word(std::uint32_t width, std::uint32_t height) {
    return u"%1x%2"_s.arg(width).arg(height);
}

/// The key of `choice` in the settings.
QString key_of(StudioChoice choice) {
    switch (choice) {
        case StudioChoice::View:
            return u"render/view"_s;
        case StudioChoice::Size:
            return u"render/size"_s;
        case StudioChoice::Quality:
            return u"render/quality"_s;
        case StudioChoice::Rig:
            return u"render/lighting"_s;
        case StudioChoice::Backdrop:
            return u"render/backdrop"_s;
        case StudioChoice::Finish:
            return u"render/finish"_s;
        case StudioChoice::Metal:
            return u"render/metal"_s;
    }
    std::unreachable();
}

}  // namespace

StudioSettings default_studio_settings() {
    const auto size = render::ImageSize::make(kFirstSize.width, kFirstSize.height);
    if (!size) {
        qFatal("The studio's first size is no picture's");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return {.size = *size,
            .look = {.finish = render::Finish::Polished,
                     .rig = render::Rig::WhiteStudio,
                     .backdrop = render::Backdrop::SeamlessFloor,
                     .quality = render::Quality::Good},
            .metal = std::nullopt,
            .view = core::StandardView::Perspective};
}

std::vector<StudioOption> studio_options(StudioChoice choice) {
    switch (choice) {
        case StudioChoice::View:
            return options_of(kViews);
        case StudioChoice::Size: {
            std::vector<StudioOption> options;
            std::ranges::transform(kSizes, std::back_inserter(options), [](const Side& side) {
                return StudioOption{.word = size_word(side.width, side.height),
                                    .title = u"%1 × %2"_s.arg(side.width).arg(side.height)};
            });
            return options;
        }
        case StudioChoice::Quality:
            return options_of(kQualities);
        case StudioChoice::Rig:
            return options_of(kRigs);
        case StudioChoice::Backdrop:
            return options_of(kBackdrops);
        case StudioChoice::Finish:
            return options_of(kFinishes);
        case StudioChoice::Metal: {
            std::vector<StudioOption> options{
                {.word = kMostUsed.toString(),
                 .title = QCoreApplication::translate("lilivy::ui::Studio", "The design's own")}};
            std::ranges::transform(
                core::kAlloys, std::back_inserter(options), [](const core::AlloyFacts& facts) {
                    return StudioOption{.word = text(facts.key), .title = alloy_title(facts.alloy)};
                });
            return options;
        }
    }
    std::unreachable();
}

QString studio_word(const StudioSettings& settings, StudioChoice choice) {
    switch (choice) {
        case StudioChoice::View:
            return word_of(kViews, settings.view);
        case StudioChoice::Size:
            return size_word(settings.size.width(), settings.size.height());
        case StudioChoice::Quality:
            return word_of(kQualities, settings.look.quality);
        case StudioChoice::Rig:
            return word_of(kRigs, settings.look.rig);
        case StudioChoice::Backdrop:
            return word_of(kBackdrops, settings.look.backdrop);
        case StudioChoice::Finish:
            return word_of(kFinishes, settings.look.finish);
        case StudioChoice::Metal:
            return settings.metal ? text(core::facts(*settings.metal).key) : kMostUsed.toString();
    }
    std::unreachable();
}

std::expected<StudioChoice, QString> take_word(StudioSettings& settings, const QString& word) {
    const QString lower = word.toLower();
    if (take_from(kViews, lower, settings.view)) {
        return StudioChoice::View;
    }
    if (take_from(kQualities, lower, settings.look.quality)) {
        return StudioChoice::Quality;
    }
    if (take_from(kRigs, lower, settings.look.rig)) {
        return StudioChoice::Rig;
    }
    if (take_from(kBackdrops, lower, settings.look.backdrop)) {
        return StudioChoice::Backdrop;
    }
    if (take_from(kFinishes, lower, settings.look.finish)) {
        return StudioChoice::Finish;
    }
    if (lower == kMostUsed) {
        settings.metal.reset();
        return StudioChoice::Metal;
    }
    if (const auto alloy = core::parse_alloy(lower.toStdString())) {
        settings.metal = *alloy;
        return StudioChoice::Metal;
    }
    if (const std::optional<Side> side = sides_of(lower)) {
        const auto size = render::ImageSize::make(side->width, side->height);
        if (!size) {
            return std::unexpected(translated(size.error().message));
        }
        settings.size = *size;
        return StudioChoice::Size;
    }
    return std::unexpected(
        QCoreApplication::translate(
            "lilivy::ui::Studio",
            "'%1' is nothing a render can be told; type a size (1600x1200), a quality (draft, "
            "good, final), a light (white-studio, dark-studio, soft-daylight), floor or "
            "transparent, polished or satin, a view (perspective, top, front, right), the alloy "
            "for plain solids (18k-yellow, auto), and for render a file to write (\"ring.png\"), "
            "or for batch and turntable a folder, with a slash (\"pictures/\")")
            .arg(word));
}

StudioSettings kept_studio_settings() {
    StudioSettings settings = default_studio_settings();
    const QSettings kept;
    for (const StudioChoice choice : kStudioChoices) {
        // Tried on a copy: a word under the wrong key sets nothing.
        StudioSettings tried = settings;
        const QString word = kept.value(key_of(choice)).toString();
        if (take_word(tried, word) == choice) {
            settings = tried;
        }
    }
    return settings;
}

void keep_studio_settings(const StudioSettings& settings) {
    QSettings kept;
    for (const StudioChoice choice : kStudioChoices) {
        kept.setValue(key_of(choice), studio_word(settings, choice));
    }
}

}  // namespace lilivy::ui
