// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QtTypes>

#include <optional>

class QByteArray;
class QWidget;

namespace lilivy::ui {
class TitleBar;
}  // namespace lilivy::ui

/// The platform's side of a window that draws its own frame (ADR030). Does
/// nothing but on Windows.
namespace lilivy::ui::detail {

/// Answers a native message to `window`, whose bar is `bar`, as
/// `QWidget::nativeEvent` was given it: the result, or nothing to leave the
/// message to Qt and the system.
[[nodiscard]] std::optional<qintptr> frame_message(QWidget& window, TitleBar& bar,
                                                   const QByteArray& type, void* message);

}  // namespace lilivy::ui::detail
