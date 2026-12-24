// SPDX-License-Identifier: GPL-3.0-or-later
// The `render`, `batch` and `turntable` commands of the command panel: how
// their words are read.

#include <QString>

#include <QtTypes>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "command_panel_internal.hpp"
#include "lilivy/core/command_line.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/render_batch.hpp"
#include "lilivy/ui/studio_settings.hpp"

namespace lilivy::ui {

using namespace Qt::StringLiterals;

namespace {

QString said_again(const QString& word) {
    return CommandPanel::tr("'%1' says again what another word did").arg(word);
}

/// Reads the words of `batch` and of `turntable` onto what the dock keeps.
class BatchWords final {
public:
    explicit BatchWords(BatchKind kind)
        : settings_{kept_studio_settings()},
          order_{.kind = kind, .settings = kept_batch_settings()} {}

    /// Takes one more word: why not, if it says nothing, or nothing new.
    std::optional<QString> take(const QString& word) {
        if (word.compare(u"replace"_s, Qt::CaseInsensitive) == 0) {
            return std::exchange(order_.replace, true) ? std::optional{said_again(word)}
                                                       : std::nullopt;
        }
        if (word.contains(u'/') || word.contains(u'\\')) {
            order_.settings.folder = word;
            return std::exchange(folder_given_, true) ? std::optional{said_again(word)}
                                                      : std::nullopt;
        }
        bool number = false;
        const qulonglong frames = word.toULongLong(&number);
        if (number && order_.kind == BatchKind::Turntable) {
            return take_frames(word, frames);
        }
        return take_setting(word);
    }

    [[nodiscard]] const StudioSettings& settings() const noexcept { return settings_; }
    [[nodiscard]] const BatchOrder& order() const noexcept { return order_; }

private:
    std::optional<QString> take_frames(const QString& word, qulonglong frames) {
        if (std::exchange(frames_given_, true)) {
            return said_again(word);
        }
        if (frames < kMinFrames || frames > kMaxFrames) {
            return CommandPanel::tr("A turntable has from %1 to %2 pictures, not %3")
                .arg(QString::number(kMinFrames), QString::number(kMaxFrames), word);
        }
        order_.settings.frames = static_cast<std::size_t>(frames);
        return std::nullopt;
    }

    std::optional<QString> take_setting(const QString& word) {
        StudioSettings read = settings_;
        const auto choice = take_word(read, word);
        if (!choice) {
            return choice.error();
        }
        const bool first = !std::ranges::contains(given_, *choice);
        if (first) {
            given_.push_back(*choice);
        }
        // A batch has many of these two, and the plain solids' metal stays.
        if (order_.kind == BatchKind::Views && *choice == StudioChoice::View) {
            return add(order_.settings.views, read.view, first, word);
        }
        if (order_.kind == BatchKind::Views && *choice == StudioChoice::Metal) {
            return add(order_.settings.metals, read.metal, first, word);
        }
        if (!first) {
            return said_again(word);
        }
        settings_ = read;
        return std::nullopt;
    }

    /// Adds `value` to `values`, in place of those kept if it is the `first`.
    template <typename Value>
    static std::optional<QString> add(std::vector<Value>& values, const Value& value, bool first,
                                      const QString& word) {
        if (first) {
            values.clear();
        }
        if (std::ranges::contains(values, value)) {
            return said_again(word);
        }
        values.push_back(value);
        return std::nullopt;
    }

    StudioSettings settings_;
    BatchOrder order_;
    std::vector<StudioChoice> given_;
    bool frames_given_ = false;
    bool folder_given_ = false;
};

}  // namespace

void CommandPanel::run_render(const core::ParsedCommand& command) {
    // From the settings as the dock keeps them; what is typed holds for this
    // picture, and leaves them alone.
    StudioSettings settings = kept_studio_settings();
    QString file;
    std::vector<StudioChoice> given;
    for (std::size_t index = 0; index < command.arguments.size(); ++index) {
        const std::size_t column = command.arguments.at(index).column;
        const QString word =
            QString::fromStdString(detail::argument_at<std::string>(command, index));
        bool again = false;
        if (word.endsWith(u".png"_s, Qt::CaseInsensitive)) {
            again = !file.isEmpty();
            file = word;
        } else {
            const auto choice = take_word(settings, word);
            if (!choice) {
                report_error(column, choice.error());
                return;
            }
            again = std::ranges::contains(given, *choice);
            given.push_back(*choice);
        }
        if (again) {
            report_error(column, said_again(word));
            return;
        }
    }
    Q_EMIT this->render_requested(settings, file);
}

void CommandPanel::run_batch(const core::ParsedCommand& command) {
    ask_for_batch(command, BatchKind::Views);
}

void CommandPanel::run_turntable(const core::ParsedCommand& command) {
    ask_for_batch(command, BatchKind::Turntable);
}

void CommandPanel::ask_for_batch(const core::ParsedCommand& command, BatchKind kind) {
    BatchWords words(kind);
    for (std::size_t index = 0; index < command.arguments.size(); ++index) {
        const QString word =
            QString::fromStdString(detail::argument_at<std::string>(command, index));
        if (const auto refusal = words.take(word)) {
            report_error(command.arguments.at(index).column, *refusal);
            return;
        }
    }
    Q_EMIT this->batch_requested(words.settings(), words.order());
}

}  // namespace lilivy::ui
