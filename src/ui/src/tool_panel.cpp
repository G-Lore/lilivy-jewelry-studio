// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/tool_panel.hpp"

#include <QAction>
#include <QApplication>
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
#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lilivy/core/gem.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/command_actions.hpp"
#include "lilivy/ui/command_form.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/decimal_spin_box.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/form_slots.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/panel_text.hpp"
#include "lilivy/ui/scrolling_panel.hpp"
#include "lilivy/ui/selection.hpp"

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

/// The places after the point a length is given to.
constexpr int kLengthDecimals = 2;

/// `length` rounded up to what a field can show, so that it is no less.
double rounded_up(double length) {
    constexpr double kSteps = 100.0;    // `kLengthDecimals` places.
    constexpr double kRounding = 1e-9;  // What a product of doubles may be over.
    return std::ceil((length * kSteps) - kRounding) / kSteps;
}

/// `number` as the command line writes it.
QString word_of(double number) {
    return QString::number(number, 'f', QLocale::FloatingPointShortest);
}

/// The cut `values` names; a round where it names none.
core::Cut cut_in(const FormValues& values) {
    const auto named = values.find("cut");
    return named == values.end()
               ? core::Cut::RoundBrilliant
               : core::parse_cut(named->second.toStdString()).value_or(core::Cut::RoundBrilliant);
}

/// Has `box` show a number of `kind` as a person writes it.
void show_as(DecimalSpinBox& box, FieldKind kind) {
    constexpr double kLengthStep = 0.1;
    constexpr double kAngleStep = 5.0;
    switch (kind) {
        case FieldKind::Length:
        case FieldKind::GemSize:
            box.setDecimals(kLengthDecimals);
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

/// Every object in `filled`, in the slots' order.
std::vector<geometry::ObjectId> joined(const FilledSlots& filled) {
    std::vector<geometry::ObjectId> all;
    for (const std::vector<geometry::ObjectId>& held : filled) {
        all.insert(all.end(), held.begin(), held.end());
    }
    return all;
}

/// That `object` is not what a slot of `kind` takes, and what is.
QString wrong_kind(const geometry::Object& object, SlotKind kind) {
    const QString name = QString::fromStdString(object.name);
    switch (kind) {
        case SlotKind::Body:
            return ToolPanel::tr("'%1' does not go here: click a solid or a surface, not a gem")
                .arg(name);
        case SlotKind::Curve:
            return ToolPanel::tr("'%1' does not go here: click a curve").arg(name);
        case SlotKind::FlatClosedCurve:
            return ToolPanel::tr("'%1' does not go here: click a closed curve that lies flat")
                .arg(name);
        case SlotKind::Solid:
            return ToolPanel::tr("'%1' does not go here: click a solid that is not a gem")
                .arg(name);
        case SlotKind::Gem:
            return ToolPanel::tr("'%1' does not go here: click a gem").arg(name);
    }
    std::unreachable();
}

}  // namespace

ToolPanel::ToolPanel(CommandPanel& commands, const CommandActions& actions,
                     DocumentController& document)
    : commands_{&commands}, actions_{&actions}, document_{&document} {
    setObjectName(u"tool_panel"_s);
    connect(commands_, &CommandPanel::settled, this, &ToolPanel::settled);
    connect(commands_, &CommandPanel::surface_answered, this, &ToolPanel::answered);
    connect(document_, &DocumentController::selection_changed, this, &ToolPanel::fit_selection);
    // An object's name, and what it is.
    connect(document_, &DocumentController::changed, this, &ToolPanel::fit_selection);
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
    fit_selection();
    // First, so that the field is shown by the time it is given the focus.
    Q_EMIT this->opened();
    // With no field, the panel has it, where Enter is Create all the same.
    QWidget* first = this;
    if (!rows_.empty()) {
        const Row& row = rows_.front();
        first = row.tick != nullptr ? row.tick : field_of(row);
    }
    first->setFocus(Qt::OtherFocusReason);
}

void ToolPanel::close_form() {
    if (stage_ == Stage::Placing) {
        end();  // It settles, which closes the form if anything was placed.
    }
    if (!open_) {
        return;
    }
    open_ = false;
    sent_.reset();
    Q_EMIT this->closed();
}

bool ToolPanel::take_pick(std::optional<geometry::ObjectId> picked, SelectMode mode) {
    if (!open_ || form_->slots.empty()) {
        return false;
    }
    if (stage_ != Stage::Asking) {
        return true;  // The slots are closed, as the fields are.
    }
    if (mode == SelectMode::Remove) {
        return false;
    }
    if (!picked) {
        return true;
    }
    const auto object = document_->document().model().object(*picked);
    if (!object) {
        return true;
    }
    if (document_->selection().contains(*picked)) {
        say(tr("'%1' is picked already: Ctrl+click lets it go")
                .arg(QString::fromStdString(object->get().name)));
        return true;
    }
    FilledSlots held = filled();
    std::optional<std::size_t> into;
    std::size_t asked = held.size() - 1;  // The slot a refusal speaks of.
    for (std::size_t index = held.size(); index > 0; --index) {
        const FormSlot& slot = form_->slots[index - 1];
        const bool room = slot.several || held.at(index - 1).empty();
        if (held.at(index - 1).empty()) {
            asked = index - 1;
        }
        // The first with room, else the last there is.
        if (suits(object->get(), slot.kind) && (room || !into)) {
            into = index - 1;
        }
    }
    if (!into) {
        say(wrong_kind(object->get(), form_->slots[asked].kind));
        return true;
    }
    std::vector<geometry::ObjectId>& slot = held.at(*into);
    if (!form_->slots[*into].several) {
        slot.clear();
    }
    slot.push_back(*picked);
    say({});
    document_->set_selection(joined(held));
    return true;
}

FilledSlots ToolPanel::filled() const {
    return fill_slots(form_->slots, document_->document().model(), document_->selection().ids());
}

void ToolPanel::fit_selection() {
    if (!open_ || form_->slots.empty()) {
        return;
    }
    const FilledSlots held = filled();
    // Heard here again if it changes anything, and then it does not.
    document_->set_selection(joined(held));
    for (std::size_t index = 0; index < held.size(); ++index) {
        const std::vector<geometry::ObjectId>& ids = held.at(index);
        QLabel& shown = *slots_.at(index);
        if (ids.empty()) {
            show_text(shown,
                      form_->slots[index].several ? tr("Click one or more") : tr("Click one"));
        } else if (ids.size() > 1) {
            show_text(shown, tr("%1 picked").arg(ids.size()));
        } else if (const auto object = document_->document().model().object(ids.front())) {
            show_name(shown, QString::fromStdString(object->get().name));
        }
    }
    create_->setEnabled(std::ranges::none_of(held, &std::vector<geometry::ObjectId>::empty));
}

void ToolPanel::say(const QString& text) {
    show_text(*message_, text);
    message_->setVisible(!text.isEmpty());
    if (!text.isEmpty()) {
        // Once it has its place: a low dock may not reach down to it.
        QTimer::singleShot(0, message_, [this] { ensureWidgetVisible(message_); });
    }
}

void ToolPanel::enter(Stage stage) {
    stage_ = stage;
    const bool asking = stage == Stage::Asking;
    // Not to whatever comes after a field that closes or a button that goes,
    // which may be Stop or Close: the next Enter would press it.
    const QWidget* const focus = QApplication::focusWidget();
    if (asking ? focus == end_ : isAncestorOf(focus)) {
        setFocus(Qt::OtherFocusReason);
    }
    asked_->setEnabled(asking);
    create_->setVisible(asking);
    end_->setVisible(!asking);
    end_->setText(stage == Stage::Placing ? tr("Done") : tr("Stop"));
}

void ToolPanel::build(const CommandForm& form) {
    form_ = &form;
    sent_.reset();
    slots_.clear();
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

    asked_ = &make_child<QWidget>(content);
    column.addWidget(asked_);
    layout_ = &make_child<QFormLayout>(*asked_);
    asked_->setLayout(layout_);
    layout_->setContentsMargins({});
    layout_->setVerticalSpacing(kGap);
    layout_->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    slots_.reserve(form.slots.size());
    for (const FormSlot& slot : form.slots) {
        add_slot(slot);
    }
    rows_.reserve(form.fields.size());
    for (const FormField& field : form.fields) {
        add_row(field);
    }
    meant_ = values();
    show_rows();

    add_buttons(content);
    message_ = &panel_text(content, u"tool_message"_s);
    message_->setVisible(false);
    column.addWidget(message_);
    column.addStretch();
    enter(Stage::Asking);
    // The scroll area owns its widget from here on.
    setWidget(&content);
}

void ToolPanel::add_buttons(QWidget& content) {
    auto& buttons = make_child<QWidget>(content);
    content.layout()->addWidget(&buttons);
    auto& row = make_child<QHBoxLayout>(buttons);
    buttons.setLayout(&row);
    row.setContentsMargins({});
    create_ =
        &add_button(buttons, row, u"tool_create"_s, form_->places ? tr("Place") : tr("Create"));
    connect(create_, &QPushButton::clicked, this, &ToolPanel::create);
    end_ = &add_button(buttons, row, u"tool_end"_s, tr("Stop"));
    connect(end_, &QPushButton::clicked, this, &ToolPanel::end);
    connect(&add_button(buttons, row, u"tool_close"_s, tr("Close")), &QPushButton::clicked, this,
            &ToolPanel::close_form);
    row.addStretch();
}

void ToolPanel::add_slot(const FormSlot& slot) {
    const QString title = form_text(slot.title);
    QLabel& shown = panel_text(*asked_, u"tool_slot_%1"_s.arg(slots_.size()));
    layout_->addRow(&make_child<QLabel>(*asked_, title), &shown);
    slots_.push_back(&shown);
}

QWidget* ToolPanel::field_of(const Row& row) {
    return row.list != nullptr ? static_cast<QWidget*>(row.list) : row.number;
}

void ToolPanel::show_rows() {
    bool shown = true;
    for (const Row& row : rows_) {
        if (row.tick != nullptr) {
            layout_->setRowVisible(row.tick, shown);
            shown = shown && row.tick->isChecked();
        }
        layout_->setRowVisible(field_of(row), shown);
        if (row.width != nullptr) {
            layout_->setRowVisible(row.width, shown && !core::takes_one_diameter(cut_in(values())));
        }
    }
}

void ToolPanel::add_row(const FormField& field) {
    const QSettings settings;
    QWidget& holder = *asked_;
    const QString name = u"tool_"_s + underscored(field.key);
    const QString kept = settings.value(setting_of(*form_, field)).toString();
    Row row{.field = &field,
            .list = nullptr,
            .number = nullptr,
            .tick = nullptr,
            .width = nullptr,
            .label = nullptr};
    if (field.tick != nullptr) {
        const QString text = form_text(field.tick);
        row.tick = &make_child<QCheckBox>(holder, text);
        row.tick->setObjectName(name + u"_on"_s);
        row.tick->setChecked(settings.value(tick_setting_of(*form_, field), false).toBool());
        connect(row.tick, &QCheckBox::toggled, this, &ToolPanel::show_rows);
        layout_->addRow(row.tick);
    }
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
    } else {
        row.number = &make_child<DecimalSpinBox>(holder);
        show_as(*row.number, field.kind);
        row.number->setRange(field.range.least, field.range.most);
        if (field.kind == FieldKind::GemSize) {
            add_size(row, kept);
        } else {
            row.number->setValue(number_in(kept, field).value_or(qstring(field.first).toDouble()));
        }
    }
    QWidget* const shown = field_of(row);
    shown->setObjectName(name);
    keep_from_wheel(*shown);
    const QString title = form_text(field.title);
    auto& label = make_child<QLabel>(holder, title);
    label.setBuddy(shown);
    layout_->addRow(&label, shown);
    if (row.width != nullptr) {
        row.label = &label;
        row.width->setObjectName(name + u"_width"_s);
        keep_from_wheel(*row.width);
        const QString width = form_text(QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Width"));
        auto& under = make_child<QLabel>(holder, width);
        under.setBuddy(row.width);
        layout_->addRow(&under, row.width);
    }
    rows_.push_back(row);
    if (row.width != nullptr) {
        fit_size(row);
    }
}

void ToolPanel::add_size(Row& row, const QString& kept) {
    const auto size_in = [&row](const QString& word) -> std::optional<core::GemSize> {
        const auto size = core::parse_gem_size(word.toStdString());
        const FormRange& range = row.field->range;
        if (!size || size->length().value() < range.least || size->length().value() > range.most) {
            return std::nullopt;
        }
        return *size;
    };
    row.width = &make_child<DecimalSpinBox>(*asked_);
    show_as(*row.width, row.field->kind);
    ratio_ = core::standard_ratio(cut_in(values()));
    std::optional<core::GemSize> size = size_in(kept);
    if (!size) {
        size = size_in(qstring(row.field->first));
    }
    if (size) {
        row.number->setValue(size->length().value());
        if (!size->is_diameter()) {
            ratio_ = size->length().value() / size->width().value();
        }
    }
    connect(row.number, &DecimalSpinBox::valueChanged, this,
            [this, index = rows_.size()] { fit_size(rows_.at(index)); });
    connect(row.width, &DecimalSpinBox::valueChanged, this,
            [this, index = rows_.size()](double width) {
                ratio_ = rows_.at(index).number->value() / width;
            });
}

void ToolPanel::fit_size(const Row& row) {
    const core::Cut cut = cut_in(values());
    row.label->setText(form_text(core::takes_one_diameter(cut)
                                     ? row.field->title
                                     : QT_TRANSLATE_NOOP("lilivy::ui::CommandForm", "Length")));
    const double length = row.number->value();
    const core::GemWidths widths = core::gem_widths(cut, core::Millimetres{length});
    const QSignalBlocker quiet(row.width);  // The ratio is not typed anew.
    row.width->setRange(rounded_up(widths.least.value()), widths.most.value());
    row.width->setValue(length / ratio_);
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
        const Row& row = rows_.at(after);
        if (row.field->nearest != nullptr) {
            fill(row, {}, meant_);
        } else if (row.width != nullptr) {
            ratio_ = core::standard_ratio(cut_in(values()));
            fit_size(row);
            show_rows();
        }
    }
}

FormValues ToolPanel::values() const {
    FormValues values;
    for (const Row& row : rows_) {
        if (row.tick != nullptr && !row.tick->isChecked()) {
            break;
        }
        QString word =
            row.list != nullptr ? row.list->currentData().toString() : word_of(row.number->value());
        if (row.width != nullptr && !core::takes_one_diameter(cut_in(values))) {
            word += u'x' + word_of(row.width->value());
        }
        values.emplace(row.field->key, std::move(word));
    }
    return values;
}

void ToolPanel::create() {
    if (!open_ || stage_ != Stage::Asking || !create_->isEnabled()) {
        return;
    }
    say({});
    // One that waits ends here, before the form listens for its own line.
    if (commands_->waiting()) {
        commands_->escape();
    }
    sent_ = values();
    stage_ = Stage::Running;
    commands_->run(compose_line(*form_, *sent_));
    if (stage_ != Stage::Running) {
        return;
    }
    // It has not settled: its command waits, or a job goes on with it.
    if (commands_->waiting()) {
        placed_ = 0;
        enter(Stage::Placing);
        say(tr("Click a surface to place one"));
    } else {
        enter(Stage::Working);
        say(tr("%1…").arg(document_->jobs().title()));
    }
}

void ToolPanel::answered(const QString& text, std::size_t placed) {
    if (stage_ != Stage::Placing) {
        return;  // One that was typed.
    }
    say(placed > placed_ ? tr("%1 placed").arg(placed) : text);
    placed_ = placed;
}

void ToolPanel::end() {
    if (stage_ == Stage::Working) {
        // The job says so when it ends (`settled`).
        document_->jobs().cancel();
    } else if (stage_ == Stage::Placing) {
        commands_->escape();
    }
}

void ToolPanel::settled(const QString& text, bool done) {
    if (!sent_) {
        return;  // A line that was typed, or another button's.
    }
    if (stage_ == Stage::Working && document_->busy()) {
        return;  // One run beside the job, which goes on.
    }
    const FormValues sent = std::move(*sent_);
    sent_.reset();
    enter(Stage::Asking);
    if (done) {
        keep(sent);
        close_form();
        return;
    }
    say(text);
}

void ToolPanel::keep(const FormValues& values) const {
    QSettings settings;
    for (const Row& row : rows_) {
        const auto held = values.find(row.field->key);
        if (row.tick != nullptr) {
            settings.setValue(tick_setting_of(*form_, *row.field), held != values.end());
        }
        // One left out keeps the value it had before, and those after it are
        // left out too.
        if (held == values.end()) {
            break;
        }
        settings.setValue(setting_of(*form_, *row.field), held->second);
    }
}

void ToolPanel::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        // Never Stop: a second Enter would undo the first.
        if (stage_ == Stage::Placing) {
            end();
        } else {
            create();
        }
        return;
    }
    ScrollingPanel::keyPressEvent(event);
}

}  // namespace lilivy::ui
