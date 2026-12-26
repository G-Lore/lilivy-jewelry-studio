// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QtGlobal>
#include <QtTypes>

#include <optional>

class QByteArray;
class QWidget;

namespace lilivy::ui {
struct FrameColours;
class TitleBar;
}  // namespace lilivy::ui

/// What only the platform can do for a window's frame (ADR030).
namespace lilivy::ui::detail {

/// Answers a native message to `window`, whose bar is `bar`, as
/// `QWidget::nativeEvent` was given it: the result, or nothing to leave the
/// message to Qt and the system. Always nothing but on Windows.
[[nodiscard]] std::optional<qintptr> frame_message(QWidget& window, TitleBar& bar,
                                                   const QByteArray& type, void* message);

#ifdef Q_OS_WIN
/// Gives the frame the system draws for `window`, which has a native window,
/// its colours. Windows takes them from version 11 (build 22000) on; before
/// it, its frames are dark or light only, as the theme is.
void colour_frame(const QWidget& window, const FrameColours& colours);
#endif

}  // namespace lilivy::ui::detail
