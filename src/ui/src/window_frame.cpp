// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/window_frame.hpp"

#include <QPoint>
#include <QtGlobal>

#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
#include <QSettings>
#include <QString>
#endif

#include <algorithm>
#include <optional>

namespace lilivy::ui {
namespace {

/// The edge or corner of the window that `point`, inside it, resizes, if any.
std::optional<FrameArea> edge_at(const FrameLayout& layout, QPoint point) noexcept {
    // How far in from each side: 0 on the outermost pixel.
    const int left = point.x() - layout.window.left();
    const int right = layout.window.right() - point.x();
    const int top = point.y() - layout.window.top();
    const int bottom = layout.window.bottom() - point.y();
    const int across = std::min(left, right);
    const int down = std::min(top, bottom);
    const int border = layout.border;
    if (std::min(across, down) >= border) {
        return std::nullopt;
    }
    const int corner = 2 * border;
    if (across < corner && down < corner) {
        if (top < bottom) {
            return left < right ? FrameArea::TopLeft : FrameArea::TopRight;
        }
        return left < right ? FrameArea::BottomLeft : FrameArea::BottomRight;
    }
    if (across < border) {
        return left < right ? FrameArea::Left : FrameArea::Right;
    }
    return top < bottom ? FrameArea::Top : FrameArea::Bottom;
}

}  // namespace

FrameArea hit_area(const FrameLayout& layout, QPoint point) noexcept {
    if (!layout.window.contains(point)) {
        return FrameArea::Client;
    }
    if (const auto edge = edge_at(layout, point)) {
        return *edge;
    }
    if (layout.close.contains(point)) {
        return FrameArea::Close;
    }
    if (layout.maximise.contains(point)) {
        return FrameArea::Maximise;
    }
    if (layout.minimise.contains(point)) {
        return FrameArea::Minimise;
    }
    if (layout.icon.contains(point)) {
        return FrameArea::SystemMenu;
    }
    if (layout.menus.contains(point)) {
        return FrameArea::Client;
    }
    return layout.bar.contains(point) ? FrameArea::Caption : FrameArea::Client;
}

bool draws_own_frame() {
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    return QSettings{}.value(kFrameSetting).toString() != QStringView(u"system");
#else
    return false;
#endif
}

}  // namespace lilivy::ui
