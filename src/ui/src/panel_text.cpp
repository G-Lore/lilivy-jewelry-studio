// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/panel_text.hpp"

#include <QChar>
#include <QLabel>
#include <QString>
#include <QWidget>

#include "lilivy/ui/make_child.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// A place to wrap at that shows nothing (ZERO WIDTH SPACE).
constexpr QChar kBreak{u'\u200B'};

}  // namespace

QLabel& panel_text(QWidget& parent, const QString& name) {
    auto& label = make_child<QLabel>(parent);
    label.setObjectName(name);
    label.setTextFormat(Qt::PlainText);
    label.setWordWrap(true);
    // Without one of its own it is as wide as its longest word at least.
    label.setMinimumWidth(1);
    return label;
}

void show_text(QLabel& label, const QString& text) {
    label.setText(text);
    // Markup, so that the tooltip wraps and nothing in the text is read as any.
    label.setToolTip(text.isEmpty()
                         ? QString()
                         : u"<p style=\"white-space:pre-wrap\">%1</p>"_s.arg(text.toHtmlEscaped()));
}

void show_path(QLabel& label, const QString& path) {
    show_text(label, path);
    QString wrapped = path;
    wrapped.replace(u'\\', u"\\"_s + kBreak).replace(u'/', u"/"_s + kBreak);
    label.setText(wrapped);
}

}  // namespace lilivy::ui
