// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/title_bar.hpp"

#include <QAbstractButton>
#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QLayout>
#include <QMenuBar>
#include <QObject>
#include <QPaintEvent>
#include <QPainter>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QSizePolicy>
#include <QString>
#include <QStyle>
#include <QWidget>

#include <algorithm>
#include <cstdint>
#include <utility>

#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/theme.hpp"
#include "lilivy/ui/window_frame.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// The bar's height, and the width of the icon's place at its left and of
/// each button at its right, in pixels.
constexpr int kBarHeight = 34;
constexpr int kIconPlace = 36;
constexpr int kButtonWidth = 46;
/// The side of the application's icon.
constexpr int kIconSide = 18;
/// How near the title comes to the menus and to the buttons.
constexpr int kTitleGap = 12;

/// The menu bar's property while the window is not the active one.
constexpr auto kDimmed = "dimmed";

/// What a button of the bar does.
enum class Role : std::uint8_t { Minimise, Maximise, Close };

/// One of the window's buttons: flat, the bar's height, filled when hovered
/// or pressed, Close in the danger colour.
class FrameButton final : public QAbstractButton {
public:
    explicit FrameButton(Role role) : role_{role} {
        setFixedSize(kButtonWidth, kBarHeight);
        // As in a system frame, the keys do not reach the window's buttons.
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter(this);
        const bool lit = underMouse() || isDown();
        Token ink = lit || isActiveWindow() ? Token::TextPrimary : Token::TextTertiary;
        if (lit && role_ == Role::Close) {
            painter.fillRect(rect(), qcolour(Token::Danger));
            // The pair that is tested at text's contrast, the other way round.
            ink = Token::BgPanel;
        } else if (lit) {
            painter.fillRect(rect(), qcolour(isDown() ? Token::BgPressed : Token::BgHover));
        }
        const QSize size(kTitleBarIconSize, kTitleBarIconSize);
        QPixmap glyph = icon().pixmap(size, devicePixelRatioF());
        if (glyph.isNull()) {
            return;
        }
        // The icon's shape in the colour above, whatever its own.
        QPainter tint(&glyph);
        tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
        tint.fillRect(QRect(QPoint(), size), qcolour(ink));
        tint.end();
        QRect place(QPoint(), size);
        place.moveCenter(rect().center());
        painter.drawPixmap(place, glyph);
    }

private:
    Role role_;
};

/// The part of `bar` that `part` covers, in the coordinates of `window`.
QRect place_in(const QWidget& window, const QWidget& part) {
    return {part.mapTo(&window, QPoint()), part.size()};
}

}  // namespace

TitleBar::TitleBar(QWidget& window, const IconSet& icons)
    : window_{&window},
      icon_{application_icon()},
      menus_{&make_child<QMenuBar>(*this)},
      minimise_{&make_child<FrameButton>(*this, Role::Minimise)},
      maximise_{&make_child<FrameButton>(*this, Role::Maximise)},
      close_{&make_child<FrameButton>(*this, Role::Close)} {
    setObjectName(u"title_bar"_s);
    setFixedHeight(kBarHeight);
    menus_->setObjectName(u"menus"_s);
    // In this bar on every platform, not in one at the top of the screen.
    menus_->setNativeMenuBar(false);
    // Exactly as wide as its menus: beside them, the bar moves the window.
    menus_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

    minimise_->setObjectName(u"minimise"_s);
    minimise_->setIcon(icons.icon("window-minimise"));
    minimise_->setAccessibleName(tr("Minimize"));
    maximise_->setObjectName(u"maximise"_s);
    close_->setObjectName(u"close"_s);
    close_->setIcon(icons.icon("dock-close"));
    close_->setAccessibleName(tr("Close"));
    maximise_icon_ = icons.icon("window-maximise");
    restore_icon_ = icons.icon("window-restore");
    connect(minimise_, &QAbstractButton::clicked, window_, &QWidget::showMinimized);
    connect(maximise_, &QAbstractButton::clicked, this, &TitleBar::toggle_maximised);
    connect(close_, &QAbstractButton::clicked, window_, &QWidget::close);

    auto& row = make_child<QHBoxLayout>(*this);
    setLayout(&row);
    row.setContentsMargins(kIconPlace, 0, 0, 0);
    row.setSpacing(0);
    row.addWidget(menus_, 0, Qt::AlignVCenter);
    row.addStretch();
    row.addWidget(minimise_);
    row.addWidget(maximise_);
    row.addWidget(close_);

    window_->installEventFilter(this);
    follow_activation();
    follow_state();
}

FrameLayout TitleBar::frame_layout() const {
    const QRect bar = place_in(*window_, *this);
    return {.window = window_->rect(),
            .border = 0,
            .bar = bar,
            .icon = QRect(bar.topLeft(), QSize(kIconPlace, bar.height())),
            .menus = place_in(*window_, *menus_),
            .minimise = place_in(*window_, *minimise_),
            .maximise = place_in(*window_, *maximise_),
            .close = place_in(*window_, *close_)};
}

QString TitleBar::full_title() const {
    return window_->windowTitle().replace(u"[*]"_s,
                                          window_->isWindowModified() ? u"*"_s : QString());
}

QRect TitleBar::title_room() const {
    const int left = menus_->geometry().right() + 1 + kTitleGap;
    const int right = minimise_->geometry().left() - kTitleGap;
    return {left, 0, std::max(right - left, 0), height()};
}

QString TitleBar::shown_title() const {
    if (only_menus_) {
        return {};
    }
    return fontMetrics().elidedText(full_title(), Qt::ElideMiddle, title_room().width());
}

QRect TitleBar::title_rect() const {
    const QRect room = title_room();
    const int wide = std::min(fontMetrics().horizontalAdvance(shown_title()), room.width());
    const int centred = (width() - wide) / 2;
    const int last = room.left() + room.width() - wide;
    return {std::clamp(centred, room.left(), last), 0, wide, height()};
}

void TitleBar::show_maximise(bool hovered, bool pressed) {
    if (maximise_->underMouse() == hovered && maximise_->isDown() == pressed) {
        return;
    }
    maximise_->setAttribute(Qt::WA_UnderMouse, hovered);
    maximise_->setDown(pressed);
    maximise_->update();
}

bool TitleBar::maximise_pressed() const { return maximise_->isDown(); }

void TitleBar::toggle_maximised() {
    if (window_->isMaximized()) {
        window_->showNormal();
    } else {
        window_->showMaximized();
    }
}

void TitleBar::show_only_menus() {
    only_menus_ = true;
    for (QAbstractButton* const button : {minimise_, maximise_, close_}) {
        button->hide();
    }
    layout()->setContentsMargins(0, 0, 0, 0);
    update();
}

void TitleBar::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(this);
    painter.fillRect(rect(), qcolour(Token::BgRaised));
    if (only_menus_) {
        return;
    }
    QRect icon(0, 0, kIconSide, kIconSide);
    icon.moveCenter(QRect(0, 0, kIconPlace, height()).center());
    icon_.paint(&painter, icon);
    painter.setPen(qcolour(window_->isActiveWindow() ? Token::TextSecondary : Token::TextTertiary));
    painter.drawText(title_rect(), Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                     shown_title());
}

bool TitleBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == window_) {
        switch (event->type()) {
            case QEvent::WindowTitleChange:
            case QEvent::ModifiedChange:
                update();
                break;
            case QEvent::WindowActivate:
            case QEvent::WindowDeactivate:
                follow_activation();
                break;
            case QEvent::WindowStateChange:
                follow_state();
                break;
            default:
                break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void TitleBar::follow_activation() {
    const bool dimmed = !window_->isActiveWindow();
    if (menus_->property(kDimmed) != dimmed) {
        menus_->setProperty(kDimmed, dimmed);
        // The style sheet's rules by property are matched when a widget is
        // polished.
        menus_->style()->unpolish(menus_);
        menus_->style()->polish(menus_);
    }
    update();
}

void TitleBar::follow_state() {
    const bool maximised = window_->isMaximized();
    maximise_->setIcon(maximised ? restore_icon_ : maximise_icon_);
    maximise_->setAccessibleName(maximised ? tr("Restore") : tr("Maximize"));
    // The button is not where it was, and the pointer may be off it.
    show_maximise(false, false);
}

}  // namespace lilivy::ui
