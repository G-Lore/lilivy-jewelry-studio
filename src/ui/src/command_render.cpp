// SPDX-License-Identifier: GPL-3.0-or-later
// The `render` command of the command panel: how its words are read.

#include <QString>

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include "command_panel_internal.hpp"
#include "lilivy/core/command_line.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/studio_settings.hpp"

namespace lilivy::ui {

using namespace Qt::StringLiterals;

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
            report_error(column, tr("'%1' says again what another word did").arg(word));
            return;
        }
    }
    Q_EMIT this->render_requested(settings, file);
}

}  // namespace lilivy::ui
