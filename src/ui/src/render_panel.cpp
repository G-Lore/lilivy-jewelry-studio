// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/render_panel.hpp"

#include <QAction>
#include <QColor>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QObject>
#include <QPaintEvent>
#include <QPainter>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QRect>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSize>
#include <QSizePolicy>
#include <QString>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstddef>
#include <utility>

#include "lilivy/ui/batch_panel.hpp"
#include "lilivy/ui/blender.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/panel_text.hpp"
#include "lilivy/ui/render_studio.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "lilivy/ui/theme.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// The picture's least height, and its size at first, in pixels.
constexpr int kLeastPicture = 140;
constexpr QSize kFirstPicture{280, 210};
/// The side of a square of the chequered ground, in pixels.
constexpr int kChequer = 8;
/// The progress bar's steps.
constexpr int kSteps = 1000;
/// Between the panel's parts, in pixels.
constexpr int kGap = 6;

/// The object name of the box for `choice`.
QString box_name(StudioChoice choice) {
    switch (choice) {
        case StudioChoice::View:
            return u"render_view"_s;
        case StudioChoice::Size:
            return u"render_size"_s;
        case StudioChoice::Quality:
            return u"render_quality"_s;
        case StudioChoice::Rig:
            return u"render_lighting"_s;
        case StudioChoice::Backdrop:
            return u"render_backdrop"_s;
        case StudioChoice::Finish:
            return u"render_finish"_s;
        case StudioChoice::Metal:
            return u"render_metal"_s;
    }
    std::unreachable();
}

QString label_of(StudioChoice choice) {
    switch (choice) {
        case StudioChoice::View:
            return RenderPanel::tr("View");
        case StudioChoice::Size:
            return RenderPanel::tr("Size");
        case StudioChoice::Quality:
            return RenderPanel::tr("Quality");
        case StudioChoice::Rig:
            return RenderPanel::tr("Lighting");
        case StudioChoice::Backdrop:
            return RenderPanel::tr("Backdrop");
        case StudioChoice::Finish:
            return RenderPanel::tr("Finish");
        case StudioChoice::Metal:
            return RenderPanel::tr("Plain solids");
    }
    std::unreachable();
}

QString hint_of(StudioChoice choice) {
    switch (choice) {
        case StudioChoice::View:
            return RenderPanel::tr("The view whose camera takes the picture");
        case StudioChoice::Size:
            return RenderPanel::tr("The picture's width and height, in pixels");
        case StudioChoice::Quality:
            return RenderPanel::tr(
                "Good takes about 8 times as long as Draft, and Final 4 times as long as Good");
        case StudioChoice::Rig:
            return RenderPanel::tr("The lights around the design");
        case StudioChoice::Backdrop:
            return RenderPanel::tr("What stands behind and under the design");
        case StudioChoice::Finish:
            return RenderPanel::tr("The finish of every metal in the picture");
        case StudioChoice::Metal:
            return RenderPanel::tr(
                "What solids with no metal of their own are shown in; the design's own is the "
                "alloy it uses most");
    }
    std::unreachable();
}

/// A text of the panel that can be copied.
QLabel& text_label(QWidget& parent, const QString& name) {
    QLabel& label = panel_text(parent, name);
    label.setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

QPushButton& button(QWidget& parent, const QString& name, const QString& text) {
    auto& made = make_child<QPushButton>(parent, text);
    made.setObjectName(name);
    return made;
}

/// A row for buttons at the end of `column`, `parent`'s: a widget of its own,
/// since `make_child` gives a layout no layout for a parent.
QHBoxLayout& row(QWidget& parent, QVBoxLayout& column) {
    auto& holder = make_child<QWidget>(parent);
    column.addWidget(&holder);
    auto& layout = make_child<QHBoxLayout>(holder);
    holder.setLayout(&layout);
    layout.setContentsMargins({});
    return layout;
}

}  // namespace

PictureView::PictureView() {
    setObjectName(u"render_picture"_s);
    setMinimumHeight(kLeastPicture);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void PictureView::show_picture(const QImage& picture) {
    picture_ = picture;
    scaled_ = {};
    update();
}

QSize PictureView::sizeHint() const { return kFirstPicture; }

void PictureView::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.fillRect(rect(), qcolour(Token::BgInput));
    if (picture_.isNull()) {
        painter.setPen(qcolour(Token::TextTertiary));
        painter.drawText(rect(), Qt::AlignCenter, RenderPanel::tr("No picture yet"));
        return;
    }
    QRect place({}, picture_.size().scaled(size(), Qt::KeepAspectRatio));
    place.moveCenter(rect().center());
    const qreal ratio = devicePixelRatio();
    const QSize pixels = (place.size().toSizeF() * ratio).toSize();
    // Scaled once for each size: a large picture takes a while.
    if (scaled_.size() != pixels) {
        scaled_ = QPixmap::fromImage(
            picture_.scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        scaled_.setDevicePixelRatio(ratio);
    }
    if (picture_.hasAlphaChannel()) {
        QPixmap tile(2 * kChequer, 2 * kChequer);
        tile.fill(qcolour(Token::BgHover));
        QPainter squares(&tile);
        const QColor other = qcolour(Token::BgPressed);
        squares.fillRect(0, 0, kChequer, kChequer, other);
        squares.fillRect(kChequer, kChequer, kChequer, kChequer, other);
        squares.end();
        painter.drawTiledPixmap(place, tile);
    }
    painter.drawPixmap(place.topLeft(), scaled_);
}

RenderPanel::RenderPanel(RenderStudio& studio, QAction& render)
    : studio_{&studio}, settings_{kept_studio_settings()} {
    setObjectName(u"render_panel"_s);
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto& content = make_child<QWidget>(*this);
    auto& column = make_child<QVBoxLayout>(content);
    content.setLayout(&column);
    column.setSpacing(kGap);

    picture_ = &make_child<PictureView>(content);
    column.addWidget(picture_, 1);
    status_ = &text_label(content, u"render_status"_s);
    column.addWidget(status_);
    progress_ = &make_child<QProgressBar>(content);
    progress_->setObjectName(u"render_progress"_s);
    progress_->setRange(0, kSteps);
    column.addWidget(progress_);

    add_choices(content, column);

    auto& buttons = row(content, column);
    render_ = &make_child<QToolButton>(content);
    render_->setObjectName(u"render_start"_s);
    render_->setDefaultAction(&render);
    render_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    render_->setFocusPolicy(Qt::TabFocus);
    buttons.addWidget(render_);
    stop_ = &button(content, u"render_stop"_s, tr("Stop"));
    stop_->setToolTip(tr("End the render, and keep what is made so far"));
    buttons.addWidget(stop_);
    save_ = &button(content, u"render_save"_s, tr("Save As..."));
    save_->setToolTip(tr("Write the picture, or the scene for Blender, to a file"));
    buttons.addWidget(save_);
    buttons.addStretch();

    auto& batch = make_child<BatchPanel>(content, studio);
    column.addWidget(&batch);
    connect(&batch, &BatchPanel::command_asked, this, &RenderPanel::command_asked);

    blender_ = &text_label(content, u"render_blender"_s);
    show_text(*blender_, tr("Blender is looked for at the first render"));
    column.addWidget(blender_);
    // The one text with markup, all of it ours.
    get_blender_ = &make_child<QLabel>(content);
    get_blender_->setObjectName(u"render_get_blender"_s);
    get_blender_->setTextFormat(Qt::RichText);
    get_blender_->setWordWrap(true);
    get_blender_->setOpenExternalLinks(true);
    get_blender_->setVisible(false);
    column.addWidget(get_blender_);
    auto& blender_buttons = row(content, column);
    locate_ = &button(content, u"render_locate"_s, tr("Locate..."));
    locate_->setToolTip(tr("Choose the Blender to render with"));
    blender_buttons.addWidget(locate_);
    test_ = &button(content, u"render_test"_s, tr("Test"));
    test_->setToolTip(tr("Look for Blender now, and say which one renders"));
    blender_buttons.addWidget(test_);
    blender_buttons.addStretch();
    // The scroll area owns its widget from here on.
    setWidget(&content);

    connect(stop_, &QPushButton::clicked, studio_, &RenderStudio::stop);
    connect(save_, &QPushButton::clicked, this, &RenderPanel::choose_file);
    connect(locate_, &QPushButton::clicked, this, &RenderPanel::choose_blender);
    connect(test_, &QPushButton::clicked, studio_, &RenderStudio::find);
    connect(studio_, &RenderStudio::phase_changed, this, &RenderPanel::phase_changed);
    connect(studio_, &RenderStudio::told, status_,
            [this](const QString& text) { show_text(*status_, text); });
    connect(
        studio_, &RenderStudio::batch_went_on, status_,
        [this](std::size_t ended, std::size_t total) {
            show_text(
                *status_,
                tr("%1 of %2 pictures done").arg(QString::number(ended), QString::number(total)));
        });
    connect(studio_, &RenderStudio::previewed, picture_, &PictureView::show_picture);
    connect(studio_, &RenderStudio::progressed, progress_,
            [this](double fraction) { progress_->setValue(static_cast<int>(fraction * kSteps)); });
    connect(studio_, &RenderStudio::blender_missing, this, &RenderPanel::blender_missing);
    phase_changed();
}

QSize RenderPanel::minimumSizeHint() const {
    QSize least = QScrollArea::minimumSizeHint();
    if (widget() != nullptr) {
        least.setWidth(std::max(least.width(), widget()->minimumSizeHint().width() +
                                                   verticalScrollBar()->sizeHint().width()));
    }
    return least;
}

bool RenderPanel::event(QEvent* event) {
    if (event->type() == QEvent::LayoutRequest) {
        updateGeometry();
    }
    return QScrollArea::event(event);
}

void RenderPanel::add_choices(QWidget& content, QVBoxLayout& column) {
    auto& choices = make_child<QWidget>(content);
    column.addWidget(&choices);
    auto& form = make_child<QFormLayout>(choices);
    choices.setLayout(&form);
    form.setContentsMargins({});
    form.setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    for (const StudioChoice choice : kStudioChoices) {
        auto& box = make_child<QComboBox>(choices);
        box.setObjectName(box_name(choice));
        box.setToolTip(hint_of(choice));
        for (const StudioOption& option : studio_options(choice)) {
            box.addItem(option.title, option.word);
        }
        const QString word = studio_word(settings_, choice);
        if (box.findData(word) < 0) {
            box.addItem(word, word);  // A size kept that the dock does not offer.
        }
        box.setCurrentIndex(box.findData(word));
        box.installEventFilter(this);
        connect(&box, &QComboBox::activated, this, [this, &box] {
            if (take_word(settings_, box.currentData().toString())) {
                keep_studio_settings(settings_);
            }
        });
        const QString text = label_of(choice);
        auto& label = make_child<QLabel>(choices, text);
        label.setObjectName(u"render_label"_s);
        label.setBuddy(&box);
        form.addRow(&label, &box);
    }
}

void RenderPanel::phase_changed() {
    const RenderStudio::Phase phase = studio_->phase();
    const bool idle = phase == RenderStudio::Phase::Idle;
    render_->setVisible(idle);
    stop_->setVisible(!idle);
    save_->setEnabled(idle && !studio_->picture().isNull());
    locate_->setEnabled(idle);
    test_->setEnabled(idle);
    progress_->setVisible(phase == RenderStudio::Phase::Preparing ||
                          phase == RenderStudio::Phase::Rendering);
    switch (phase) {
        case RenderStudio::Phase::Idle:
            // The studio says how it went after this; a job cancelled says
            // nothing here.
            show_text(*status_, {});
            picture_->show_picture(studio_->picture());
            break;
        case RenderStudio::Phase::Checking:
            show_text(*status_, tr("Looking for Blender..."));
            break;
        case RenderStudio::Phase::Preparing:
            progress_->setValue(0);
            break;
        case RenderStudio::Phase::Rendering:
            break;
        case RenderStudio::Phase::Saving:
            show_text(*status_, tr("Blender is saving the scene..."));
            break;
    }
    if (const auto& blender = studio_->blender()) {
        show_text(*blender_, tr("Blender %1.%2.%3 at %4")
                                 .arg(blender->version.major)
                                 .arg(blender->version.minor)
                                 .arg(blender->version.patch)
                                 .arg(QDir::toNativeSeparators(blender->path)));
        get_blender_->setVisible(false);
    }
}

void RenderPanel::blender_missing(const QString& reason) {
    show_text(*status_, tr("There is no Blender to render with: see below"));
    show_text(*blender_, reason);
    // One chosen before is the only one looked for (`find_blender`), so a new
    // one has to be chosen too.
    const QString advice =
        QSettings{}.contains(kBlenderSetting)
            ? tr("Pictures are made by Blender, a free program: install version 5.3 or newer from "
                 "%1, then press Locate and choose it.")
            : tr("Pictures are made by Blender, a free program: install version 5.3 or newer from "
                 "%1, then press Test.");
    get_blender_->setText(
        advice.arg(u"<a href=\"https://www.blender.org/download/\">blender.org</a>"_s));
    get_blender_->setVisible(true);
}

bool RenderPanel::eventFilter(QObject* watched, QEvent* event) {
    // Ignored, it goes on to the panel, which scrolls. An open list is
    // another widget, and scrolls as ever.
    if (event->type() == QEvent::Wheel && qobject_cast<QComboBox*>(watched) != nullptr) {
        event->ignore();
        return true;
    }
    return QScrollArea::eventFilter(watched, event);
}

void RenderPanel::choose_file() {
    const QString picture = tr("Picture (*.png)");
    const QString scene = tr("Scene for Blender (*.blend)");
    QFileDialog dialog(this, tr("Save Render As"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilters({picture, scene});
    // Appended to a name typed without one before the dialog asks about
    // overwriting, so the question is about the file really written.
    dialog.setDefaultSuffix(u"png"_s);
    connect(&dialog, &QFileDialog::filterSelected, &dialog,
            [&dialog, scene](const QString& chosen) {
                dialog.setDefaultSuffix(chosen == scene ? u"blend"_s : u"png"_s);
            });
    if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty()) {
        studio_->save_as(dialog.selectedFiles().constFirst());
    }
}

void RenderPanel::choose_blender() {
#ifdef Q_OS_WIN
    const QString filter = tr("Blender (blender.exe);;Programs (*.exe)");
#else
    const QString filter;
#endif
    const QString path = QFileDialog::getOpenFileName(this, tr("Locate Blender"), {}, filter);
    if (!path.isEmpty()) {
        studio_->locate(path);
    }
}

}  // namespace lilivy::ui
