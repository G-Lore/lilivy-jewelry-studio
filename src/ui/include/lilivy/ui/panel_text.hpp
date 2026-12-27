// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QLabel>
#include <QString>
#include <QWidget>

namespace lilivy::ui {

/// A text of a dock, child of `parent`, wrapped and never read as markup: it
/// may hold a path. However long a word of it is, it does not widen the dock:
/// a Windows path has no place to wrap at, and would push what is beside and
/// under it out of sight.
QLabel& panel_text(QWidget& parent, const QString& name);

/// Shows `text` in `label`, and whole in its tooltip, for a word cut off.
void show_text(QLabel& label, const QString& text);

/// Shows `name`, which may be as long as a file gives it, in `label`: wrapped
/// at `_` and `:` as at a space, and anywhere in a long word, with its middle
/// left out where it would take more than a few lines. It is whole in the
/// tooltip. What `label` shows is not fit to be copied, as with `show_path`.
void show_name(QLabel& label, const QString& name);

/// Shows the native `path` in `label`, wrapped at its separators, and as it is
/// in its tooltip. What `label` shows is not fit to be copied: it holds
/// characters that `path` does not.
void show_path(QLabel& label, const QString& path);

}  // namespace lilivy::ui
