// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/panel_text.hpp"

#include <QChar>
#include <QFontMetrics>
#include <QLabel>
#include <QString>
#include <QTextBoundaryFinder>
#include <QWidget>

#include "lilivy/ui/make_child.hpp"

namespace lilivy::ui {
namespace {

using namespace Qt::StringLiterals;

/// A place to wrap at that shows nothing (ZERO WIDTH SPACE).
constexpr QChar kBreak{u'\u200B'};

/// How much of a name is shown, in pixels of one line: some three lines of a
/// dock.
constexpr int kNameLength = 480;

/// A longer word than this, in pixels, may not fit in a line of a dock.
constexpr int kLongWord = 100;

/// `name` with places to wrap at: after `_` and `:`, and anywhere in a word
/// that may not fit in a line.
QString breakable(const QString& name, const QFontMetrics& metrics) {
    QString shown;
    QString word;
    const auto end_word = [&shown, &word, &metrics] {
        if (metrics.horizontalAdvance(word) > kLongWord) {
            QTextBoundaryFinder ends(QTextBoundaryFinder::Grapheme, word);
            qsizetype from = 0;
            for (qsizetype to = ends.toNextBoundary(); to != -1; to = ends.toNextBoundary()) {
                shown += word.sliced(from, to - from) + kBreak;
                from = to;
            }
        } else {
            shown += word;
        }
        word.clear();
    };
    for (const QChar character : name) {
        if (character.isSpace()) {
            end_word();
            shown += character;
            continue;
        }
        word += character;
        if (character == u'_' || character == u':') {
            end_word();
            shown += kBreak;
        }
    }
    end_word();
    return shown;
}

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

void show_name(QLabel& label, const QString& name) {
    show_text(label, name);
    const QFontMetrics metrics = label.fontMetrics();
    label.setText(breakable(metrics.elidedText(name, Qt::ElideMiddle, kNameLength), metrics));
}

void show_path(QLabel& label, const QString& path) {
    show_text(label, path);
    QString wrapped = path;
    wrapped.replace(u'\\', u"\\"_s + kBreak).replace(u'/', u"/"_s + kBreak);
    label.setText(wrapped);
}

}  // namespace lilivy::ui
