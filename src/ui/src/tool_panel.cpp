// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/tool_panel.hpp"

#include <QAction>
#include <QByteArrayView>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMargins>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSize>
#include <QString>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "lilivy/ui/command_actions.hpp"
#include "lilivy/ui/command_form.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/decimal_spin_box.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/panel_text.hpp"
#include "lilivy/ui/scrolling_panel.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// Between the panel's parts, and its rows, in pixels: near enough for the
/// longest form to show whole in a window 800 pixels high.
constexpr int kGap = 3;

QString qstring(std::string_view text) { return QString::fromUtf8(QByteArrayView(text)); }

/// `name` with its spaces as underscores, as object names and settings have it.
QString underscored(std::string_view name) { return qstring(name).replace(u' ', u'_'); }

/// Where what the field `key` of `form` holds is kept.
QString setting_of(const CommandForm& form, const FormField& field) {
    return u"tool/%1/%2"_s.arg(underscored(form.command), underscored(field.key));
}

/// Where it is kept whether the tick box over `field` is on.
QString tick_setting_of(const CommandForm& form, const FormField& field) {
    return setting_of(form, field) + u"_on"_s;
}

/// The number `word` says, if it says one that `field` takes.
std::optional<double> number_in(const QString& word, const FormField& field) {
    bool read = false;
    const double value = word.toDouble(&read);
    // Said so that "nan", which reads as a number, is not in the range.
    if (read && value >= field.range.least && value <= field.range.most) {
        return value;
    }
    return std::nullopt;
}

/// Has `box` show a number of `kind` as a person writes it.
void show_as(DecimalSpinBox& box, FieldKind kind) {
    constexpr double kLengthStep = 0.1;
    constexpr double kAngleStep = 5.0;
    switch (kind) {
        case FieldKind::Length:
            box.setDecimals(2);
            box.setSingleStep(kLengthStep);
            box.setSuffix(ToolPanel::tr(" mm"));
            break;
        case FieldKind::Angle:
            box.setDecimals(1);
            box.setSingleStep(kAngleStep);
            box.setSuffix(u"°"_s);
            break;
        case FieldKind::Number:
            box.setDecimals(2);
            box.setSingleStep(kLengthStep);
            break;
        case FieldKind::Count:
        case FieldKind::Choice:  // No number.
            box.setDecimals(0);
            break;
    }
}

/// A button at the end of `row`, `parent`'s. Enter presses it where it has the
/// focus, and is Create elsewhere.
QPushButton& add_button(QWidget& parent, QHBoxLayout& row, const QString& name,
                        const QString& text) {
    auto& made = make_child<QPushButton>(parent, text);
    made.setObjectName(name);
    made.setAutoDefault(true);
    row.addWidget(&made);
    return made;
}

/// What every field of `form` holds the first time.
FormValues first_values(const CommandForm& form) {
    FormValues values;
    for (const FormField& field : form.fields) {
        values.emplace(field.key, qstring(field.first));
    }
    return values;
}

}  // namespace

ToolPanel::ToolPanel(CommandPanel& commands, const CommandActions& actions)
    : commands_{&commands}, actions_{&actions} {
    setObjectName(u"tool_panel"_s);
    connect(commands_, &CommandPanel::settled, this, &ToolPanel::settled);
}

void ToolPanel::open_form(std::string_view command) {
    const CommandForm* const form = form_of(command);
    if (form == nullptr) {
        return;
    }
    if (!open_ || form != form_) {
        build(*form);
    }
    open_ = true;
    // First, so that the field is shown by the time it is given the focus.
    Q_EMIT this->opened();
    const Row& first = rows_.front();
    QWidget* const field = first.list != nullptr ? static_cast<QWidget*>(first.list) : first.number;
    field->setFocus(Qt::OtherFocusReason);
}

void ToolPanel::close_form() {
    if (!open_) {
        return;
    }
    open_ = false;
    sent_.reset();
    Q_EMIT this->closed();
}

void ToolPanel::build(const CommandForm& form) {
    form_ = &form;
    sent_.reset();
    rows_.clear();
    // Later: what asks for another form may be a child of the old one.
    if (QWidget* const old = takeWidget(); old != nullptr) {
        old->deleteLater();
    }
    auto& content = make_child<QWidget>(*this);
    auto& column = make_child<QVBoxLayout>(content);
    content.setLayout(&column);
    column.setSpacing(kGap);
    const QMargins margins = column.contentsMargins();
    column.setContentsMargins(margins.left(), 0, margins.right(), 0);

    if (const QAction* const action = actions_->action(form.command); action != nullptr) {
        // The one widget that shows an icon and a text, drawn anew with the
        // theme. It is no button here.
        auto& heading = make_child<QToolButton>(content);
        heading.setObjectName(u"tool_heading"_s);
        heading.setIcon(action->icon());
        heading.setIconSize(QSize(kPanelIconSize, kPanelIconSize));
        heading.setText(action->text());
        heading.setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        heading.setAutoRaise(true);
        heading.setFocusPolicy(Qt::NoFocus);
        heading.setAttribute(Qt::WA_TransparentForMouseEvents);
        column.addWidget(&heading);
    }

    auto& holder = make_child<QWidget>(content);
    column.addWidget(&holder);
    auto& layout = make_child<QFormLayout>(holder);
    holder.setLayout(&layout);
    layout.setContentsMargins({});
    layout.setVerticalSpacing(kGap);
    layout.setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    rows_.reserve(form.fields.size());
    for (const FormField& field : form.fields) {
        add_row(holder, layout, field);
    }
    meant_ = values();

    auto& buttons = make_child<QWidget>(content);
    column.addWidget(&buttons);
    auto& row = make_child<QHBoxLayout>(buttons);
    buttons.setLayout(&row);
    row.setContentsMargins({});
    connect(&add_button(buttons, row, u"tool_create"_s, tr("Create")), &QPushButton::clicked, this,
            &ToolPanel::create);
    connect(&add_button(buttons, row, u"tool_close"_s, tr("Close")), &QPushButton::clicked, this,
            &ToolPanel::close_form);
    row.addStretch();
    message_ = &panel_text(content, u"tool_message"_s);
    message_->setVisible(false);
    column.addWidget(message_);
    column.addStretch();
    // The scroll area owns its widget from here on.
    setWidget(&content);
}

void ToolPanel::add_row(QWidget& holder, QFormLayout& layout, const FormField& field) {
    const QSettings settings;
    const QString name = u"tool_"_s + underscored(field.key);
    const QString kept = settings.value(setting_of(*form_, field)).toString();
    Row row{.field = &field, .list = nullptr, .number = nullptr, .tick = nullptr};
    if (field.tick != nullptr) {
        const QString text = form_text(field.tick);
        row.tick = &make_child<QCheckBox>(holder, text);
        row.tick->setObjectName(name + u"_on"_s);
        row.tick->setChecked(settings.value(tick_setting_of(*form_, field), false).toBool());
        layout.addRow(row.tick);
    }
    QWidget* shown = nullptr;
    if (field.kind == FieldKind::Choice) {
        row.list = &make_child<QComboBox>(holder);
        fill(row, kept, first_values(*form_));
        connect(row.list, &QComboBox::currentIndexChanged, this,
                [this, index = rows_.size()] { chosen(index); });
        if (field.nearest != nullptr) {
            // The one shown, chosen again, is meant too, and changes no index.
            connect(row.list, &QComboBox::activated, this,
                    [this, index = rows_.size()] { chosen(index); });
        }
        shown = row.list;
    } else {
        row.number = &make_child<DecimalSpinBox>(holder);
        show_as(*row.number, field.kind);
        row.number->setRange(field.range.least, field.range.most);
        row.number->setValue(number_in(kept, field).value_or(qstring(field.first).toDouble()));
        shown = row.number;
    }
    shown->setObjectName(name);
    keep_from_wheel(*shown);
    const QString title = form_text(field.title);
    auto& label = make_child<QLabel>(holder, title);
    label.setBuddy(shown);
    layout.addRow(&label, shown);
    rows_.push_back(row);

    // Under the last tick box there is, this field shows while it is on.
    const auto last = std::ranges::find_if(rows_.rbegin(), rows_.rend(),
                                           [](const Row& each) { return each.tick != nullptr; });
    if (last != rows_.rend()) {
        const QCheckBox* const tick = last->tick;
        layout.setRowVisible(shown, tick->isChecked());
        connect(tick, &QCheckBox::toggled, &layout,
                [&layout, shown](bool on) { layout.setRowVisible(shown, on); });
    }
}

void ToolPanel::fill(const Row& row, const QString& word, const FormValues& before) {
    const QSignalBlocker quiet(row.list);  // This is no choice of the user's.
    row.list->clear();
    const FormValues now = values();
    for (const FormChoice& choice : row.field->choices(now)) {
        row.list->addItem(choice.title, choice.word);
    }
    int at = row.list->findData(word);
    if (at < 0 && row.field->nearest != nullptr) {
        at = row.list->findData(row.field->nearest(before, now));
    }
    if (at < 0) {
        at = row.list->findData(qstring(row.field->first));
    }
    row.list->setCurrentIndex(std::max(at, 0));
}

void ToolPanel::chosen(std::size_t index) {
    if (rows_.at(index).field->nearest != nullptr) {
        meant_ = values();
    }
    for (std::size_t after = index + 1; after < rows_.size(); ++after) {
        if (const Row& row = rows_.at(after); row.field->nearest != nullptr) {
            fill(row, {}, meant_);
        }
    }
}

FormValues ToolPanel::values() const {
    FormValues values;
    for (const Row& row : rows_) {
        if (row.tick != nullptr && !row.tick->isChecked()) {
            break;
        }
        values.emplace(row.field->key, row.list != nullptr
                                           ? row.list->currentData().toString()
                                           : QString::number(row.number->value(), 'f',
                                                             QLocale::FloatingPointShortest));
    }
    return values;
}

void ToolPanel::create() {
    if (!open_ || form_ == nullptr) {
        return;
    }
    message_->setVisible(false);
    // One that waits ends here, before the form listens for its own line.
    if (commands_->waiting()) {
        commands_->escape();
    }
    sent_ = values();
    commands_->run(compose_line(*form_, *sent_));
}

void ToolPanel::settled(const QString& text, bool done) {
    if (!sent_) {
        return;  // A line that was typed, or another button's.
    }
    const FormValues sent = std::move(*sent_);
    sent_.reset();
    if (done) {
        keep(sent);
        close_form();
        return;
    }
    show_text(*message_, text);
    message_->setVisible(true);
    // Once it has its place: a low dock may not reach down to it.
    QTimer::singleShot(0, message_, [this] { ensureWidgetVisible(message_); });
}

void ToolPanel::keep(const FormValues& values) const {
    QSettings settings;
    for (const Row& row : rows_) {
        const auto held = values.find(row.field->key);
        if (row.tick != nullptr) {
            settings.setValue(tick_setting_of(*form_, *row.field), held != values.end());
        }
        // One left out keeps the value it had before.
        if (held != values.end()) {
            settings.setValue(setting_of(*form_, *row.field), held->second);
        }
    }
}

void ToolPanel::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        create();
        return;
    }
    ScrollingPanel::keyPressEvent(event);
}

}  // namespace lilivy::ui
