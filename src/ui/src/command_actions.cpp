// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/command_actions.hpp"

#include <QAction>
#include <QByteArrayView>
#include <QCoreApplication>
#include <QString>

#include <algorithm>
#include <string_view>

#include "lilivy/ui/command_catalogue.hpp"
#include "lilivy/ui/command_form.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/make_child.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// `text`, marked in `kCommands`, translated.
QString translated(const char* text) {
    return QCoreApplication::translate("lilivy::ui::CommandActions", text);
}

/// The tooltip of `command`'s button: its label and typed name over its
/// sentence, so that every button teaches the command it runs.
QString tooltip_of(const CommandDescriptor& command) {
    return u"<p><b>%1</b> (<code>%2</code>)<br/>%3</p>"_s.arg(
        translated(command.label).toHtmlEscaped(),
        QString::fromUtf8(QByteArrayView(command.name)).toHtmlEscaped(),
        translated(command.tooltip).toHtmlEscaped());
}

}  // namespace

CommandActions::CommandActions(CommandPanel& panel, const DocumentController& document,
                               const IconSet& icons)
    : document_{&document} {
    actions_.reserve(kCommands.size());
    for (const CommandDescriptor& command : kCommands) {
        const QString label = translated(command.label);
        auto& made = make_child<QAction>(*this, label);
        made.setObjectName(action_name(command.name));
        made.setToolTip(tooltip_of(command));
        made.setStatusTip(translated(command.tooltip));
        if (has_button(command)) {
            made.setIcon(icons.icon(icon_name(command.name)));
        }
        const std::string_view name = command.name;
        connect(&made, &QAction::triggered, this, [this, &panel, name] {
            const QString typed = QString::fromUtf8(QByteArrayView(name));
            if (form_of(name) != nullptr) {
                Q_EMIT this->form_asked(typed);
                return;
            }
            panel.run(typed);
            Q_EMIT this->triggered(typed);
        });
        actions_.push_back({.name = name, .needs = command.needs, .action = &made});
    }
    connect(&document, &DocumentController::changed, this, &CommandActions::update_enabled);
    connect(&document, &DocumentController::selection_changed, this,
            &CommandActions::update_enabled);
    connect(&document, &DocumentController::busy_changed, this, &CommandActions::update_enabled);
    update_enabled();
}

QAction* CommandActions::action(std::string_view name) const {
    const auto found = std::ranges::find(actions_, name, &Entry::name);
    return found == actions_.end() ? nullptr : found->action;
}

void CommandActions::update_enabled() {
    const bool selected = !document_->selection().ids().empty();
    const geometry::Document& current = document_->document();
    for (const Entry& entry : actions_) {
        switch (entry.needs) {
            case Needs::Nothing:
                entry.action->setEnabled(true);
                break;
            case Needs::Selection:
                entry.action->setEnabled(selected);
                break;
            case Needs::Undo:
                entry.action->setEnabled(!document_->busy() && current.can_undo());
                break;
            case Needs::Redo:
                entry.action->setEnabled(!document_->busy() && current.can_redo());
                break;
        }
    }
}

}  // namespace lilivy::ui
