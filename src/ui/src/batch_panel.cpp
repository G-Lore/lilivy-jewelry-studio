// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/batch_panel.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QEvent>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QString>
#include <QStringList>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <optional>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/ui/file_path.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/panel_text.hpp"
#include "lilivy/ui/render_batch.hpp"
#include "lilivy/ui/render_studio.hpp"
#include "lilivy/ui/studio_settings.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// The heights of the list of metals and of that of names, in pixels: a few
/// lines of each, which scroll.
constexpr int kMetalsHeight = 112;
constexpr int kNamesHeight = 84;
/// The boxes of views side by side.
constexpr int kViewColumns = 2;

/// A widget at the end of `column` for others side by side.
QHBoxLayout& row(QWidget& holder, QVBoxLayout& column) {
    column.addWidget(&holder);
    auto& layout = make_child<QHBoxLayout>(holder);
    holder.setLayout(&layout);
    layout.setContentsMargins({});
    return layout;
}

/// The view, or the metal, that `word` names.
core::StandardView view_of(const QString& word) {
    StudioSettings settings = default_studio_settings();
    return take_word(settings, word) ? settings.view : core::StandardView::Perspective;
}

std::optional<core::Alloy> metal_of(const QString& word) {
    StudioSettings settings = default_studio_settings();
    return take_word(settings, word) ? settings.metal : std::nullopt;
}

}  // namespace

BatchPanel::BatchPanel(RenderStudio& studio) : studio_{&studio}, settings_{kept_batch_settings()} {
    setObjectName(u"render_batch"_s);
    auto& column = make_child<QVBoxLayout>(*this);
    setLayout(&column);
    column.setContentsMargins({});
    auto& header = make_child<QToolButton>(*this);
    header.setObjectName(u"batch_header"_s);
    header.setText(tr("Batch"));
    header.setToolTip(tr("Many pictures at once, written to a folder"));
    header.setCheckable(true);
    header.setArrowType(Qt::RightArrow);
    header.setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    column.addWidget(&header);
    auto& body = make_child<QWidget>(*this);
    body.setVisible(false);
    column.addWidget(&body);
    connect(&header, &QToolButton::toggled, &body, [&header, &body](bool open) {
        header.setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        body.setVisible(open);
    });
    auto& parts = make_child<QVBoxLayout>(body);
    body.setLayout(&parts);
    parts.setContentsMargins({});

    kind_ = &make_child<QComboBox>(body);
    kind_->setObjectName(u"batch_kind"_s);
    kind_->addItem(tr("Views and metals"));
    kind_->addItem(tr("Turntable"));
    kind_->setToolTip(tr("Every view chosen in every metal chosen, or one view all the way round"));
    kind_->installEventFilter(this);
    parts.addWidget(kind_);

    auto& chosen = make_child<QWidget>(body);
    views_ = &chosen;
    parts.addWidget(&chosen);
    auto& choices = make_child<QVBoxLayout>(chosen);
    chosen.setLayout(&choices);
    choices.setContentsMargins({});
    auto& views = make_child<QWidget>(chosen);
    choices.addWidget(&views);
    add_views(views);
    metals_ = &make_child<QListWidget>(chosen);
    choices.addWidget(metals_);
    add_metals(*metals_);

    auto& round = make_child<QWidget>(body);
    turn_ = &round;
    auto& turn = row(round, parts);
    frames_ = &make_child<QSpinBox>(round);
    frames_->setObjectName(u"batch_frames"_s);
    frames_->setRange(static_cast<int>(kMinFrames), static_cast<int>(kMaxFrames));
    frames_->setValue(static_cast<int>(settings_.frames));
    frames_->setSuffix(tr(" pictures"));
    frames_->setToolTip(tr("How many pictures go once round the design, from the view above"));
    frames_->installEventFilter(this);
    turn.addWidget(frames_);
    turn.addStretch();

    auto& place = make_child<QWidget>(body);
    auto& place_row = row(place, parts);
    folder_ = &panel_text(place, u"batch_folder"_s);
    place_row.addWidget(folder_, 1);
    auto& choose = make_child<QPushButton>(place, tr("Folder..."));
    choose.setObjectName(u"batch_choose"_s);
    choose.setToolTip(tr("Choose the folder the pictures are written to"));
    place_row.addWidget(&choose);

    count_ = &panel_text(body, u"batch_count"_s);
    parts.addWidget(count_);
    names_ = &make_child<QPlainTextEdit>(body);
    names_->setObjectName(u"batch_names"_s);
    names_->setReadOnly(true);
    names_->setLineWrapMode(QPlainTextEdit::NoWrap);
    names_->setFixedHeight(kNamesHeight);
    parts.addWidget(names_);
    start_ = &make_child<QPushButton>(body, tr("Render Batch"));
    start_->setObjectName(u"batch_start"_s);
    parts.addWidget(start_);

    connect(kind_, &QComboBox::currentIndexChanged, this, &BatchPanel::refresh);
    connect(metals_, &QListWidget::itemChanged, this, &BatchPanel::take_choices);
    connect(frames_, &QSpinBox::valueChanged, this, &BatchPanel::take_choices);
    connect(&choose, &QPushButton::clicked, this, &BatchPanel::choose_folder);
    connect(start_, &QPushButton::clicked, this, &BatchPanel::start);
    connect(studio_, &RenderStudio::design_named, this, &BatchPanel::refresh);
    connect(studio_, &RenderStudio::phase_changed, this, &BatchPanel::refresh);
    refresh();
}

void BatchPanel::add_views(QWidget& parent) {
    auto& grid = make_child<QGridLayout>(parent);
    parent.setLayout(&grid);
    grid.setContentsMargins({});
    for (const StudioOption& option : studio_options(StudioChoice::View)) {
        auto& box = make_child<QCheckBox>(parent, option.title);
        box.setObjectName(u"batch_view_"_s + option.word);
        box.setProperty("word", option.word);
        box.setChecked(std::ranges::contains(settings_.views, view_of(option.word)));
        const auto place = static_cast<int>(view_boxes_.size());
        grid.addWidget(&box, place / kViewColumns, place % kViewColumns);
        view_boxes_.push_back(&box);
        connect(&box, &QCheckBox::toggled, this, &BatchPanel::take_choices);
    }
}

void BatchPanel::add_metals(QListWidget& list) {
    list.setObjectName(u"batch_metals"_s);
    list.setFixedHeight(kMetalsHeight);
    list.setToolTip(
        tr("The metals every metal part is shown in, one picture for each; the design "
           "stays as it is"));
    for (const StudioOption& option : studio_options(StudioChoice::Metal)) {
        list.addItem(option.title);
        QListWidgetItem* item = list.item(list.count() - 1);
        item->setData(Qt::UserRole, option.word);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(std::ranges::contains(settings_.metals, metal_of(option.word))
                                ? Qt::Checked
                                : Qt::Unchecked);
    }
}

BatchKind BatchPanel::kind() const {
    return kind_->currentIndex() == 0 ? BatchKind::Views : BatchKind::Turntable;
}

std::vector<BatchPicture> BatchPanel::pictures() const {
    // No name says which view a turntable is of.
    return batch_pictures(kind(), settings_, core::StandardView::Perspective, studio_->design());
}

void BatchPanel::take_choices() {
    settings_.views.clear();
    for (const QCheckBox* box : view_boxes_) {
        if (box->isChecked()) {
            settings_.views.push_back(view_of(box->property("word").toString()));
        }
    }
    settings_.metals.clear();
    for (int index = 0; index < metals_->count(); ++index) {
        const QListWidgetItem* item = metals_->item(index);
        if (item->checkState() == Qt::Checked) {
            settings_.metals.push_back(metal_of(item->data(Qt::UserRole).toString()));
        }
    }
    settings_.frames = static_cast<std::size_t>(frames_->value());
    keep_batch_settings(settings_);
    refresh();
}

void BatchPanel::refresh() {
    views_->setVisible(kind() == BatchKind::Views);
    turn_->setVisible(kind() == BatchKind::Turntable);
    show_path(*folder_,
              settings_.folder.isEmpty() ? tr("No folder chosen") : shown_path(settings_.folder));
    const std::vector<BatchPicture> made = pictures();
    QStringList names;
    std::ranges::transform(made, std::back_inserter(names), &BatchPicture::file);
    QString count = tr("%1 pictures, the rest of each as set above:").arg(made.size());
    if (made.empty()) {
        count = tr("Choose a view and a metal");
    } else if (made.size() == 1) {
        count = tr("1 picture, the rest of it as set above:");
    }
    count_->setText(count);
    names_->setPlainText(names.join(u'\n'));
    start_->setEnabled(!made.empty() && !settings_.folder.isEmpty() &&
                       studio_->phase() == RenderStudio::Phase::Idle);
}

void BatchPanel::choose_folder() {
    QFileDialog dialog(this, tr("Folder for the Pictures"), settings_.folder);
    dialog.setFileMode(QFileDialog::Directory);
    dialog.setOption(QFileDialog::ShowDirsOnly);
    if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty()) {
        settings_.folder = dialog.selectedFiles().constFirst();
        keep_batch_settings(settings_);
        refresh();
    }
}

void BatchPanel::start() {
    // Before the question: another design may open under it, whose files are
    // not those it names.
    if (studio_->refuses_a_job()) {
        return;
    }
    QString line = kind() == BatchKind::Views ? u"batch"_s : u"turntable"_s;
    const std::vector<BatchPicture> made = pictures();
    if (const QStringList there = files_there(made, settings_.folder); !there.isEmpty()) {
        QMessageBox question(QMessageBox::Warning, tr("Files are there already"),
                             tr("%1 of the %2 files are in the folder already. Write over them?")
                                 .arg(QString::number(there.size()), QString::number(made.size())),
                             QMessageBox::Yes | QMessageBox::Cancel, this);
        question.setObjectName(u"batch_replace"_s);
        question.setDetailedText(there.join(u'\n'));
        question.setDefaultButton(QMessageBox::Cancel);
        question.setEscapeButton(QMessageBox::Cancel);
        if (question.exec() != QMessageBox::Yes) {
            return;
        }
        line += u" replace"_s;
    }
    Q_EMIT this->command_asked(line);
}

bool BatchPanel::eventFilter(QObject* watched, QEvent* event) {
    // Ignored, it goes on to the dock, which scrolls.
    if (event->type() == QEvent::Wheel) {
        event->ignore();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

}  // namespace lilivy::ui
