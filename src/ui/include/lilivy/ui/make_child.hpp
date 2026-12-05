// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QWidget>

#include <concepts>
#include <utility>

namespace lilivy::ui {

/// Whether a `Parent` can own a `T` through Qt's parent ownership: both are
/// QObjects, and a widget's parent is itself a widget (Qt refuses to parent
/// a widget to a plain QObject).
template <typename T, typename Parent>
concept ChildOf = std::derived_from<T, QObject> && std::derived_from<Parent, QObject> &&
                  (!std::derived_from<T, QWidget> || std::derived_from<Parent, QWidget>);

/// Creates a `T` from `args` and hands it to `parent`, which deletes it when
/// it is deleted itself (Qt parent ownership). The result is a reference: the
/// caller never owns it, and must not delete it.
///
/// The only way to create a parented QObject (CODING_STANDARD.md §1, rule 5).
/// The parent is a reference, so a child without an owner cannot be written,
/// and this is the single owning `new` the safe-subset checks let through.
///
/// The child is constructed without a parent and adopted after. A plain
/// widget becomes an ordinary child; one whose constructor chose a window
/// type, such as a `QDialog` or a `QMenu`, stays a window of its own. A
/// widget meant as a plain `Qt::Window` (a second main window) cannot be told
/// apart from a plain one, and needs `setWindowFlag(Qt::Window)` after. A
/// class whose constructor does more with a parent than adopt,
/// such as a `QLayout` installing itself on its widget, needs that step done
/// at the call site (`widget.setLayout(&layout)`).
///
/// Pass named values, not temporaries: GCC 13 warns (`-Wdangling-reference`,
/// an error here) when a reference returned from a call with a temporary
/// argument is kept, even though the reference here is to the new child.
template <typename T, typename Parent, typename... Args>
    requires ChildOf<T, Parent>
T& make_child(Parent& parent, Args&&... args) {
    // Owned by `parent` from the next statement on: Qt deletes it with its parent.
    T* child = new T(std::forward<Args>(args)...);  // NOLINT(cppcoreguidelines-owning-memory)
    if constexpr (std::derived_from<T, QWidget>) {
        // Qt makes every widget built without a parent a Qt::Window, so that
        // type says nothing about the class: setParent(QWidget*) resets it to
        // a plain child. Any other type (Qt::Dialog, Qt::Popup, Qt::Tool...)
        // was the constructor's choice, and setParent alone would reset it
        // too, embedding a dialog or a menu in its parent: keep those flags.
        if (child->windowType() == Qt::Window) {
            child->setParent(&parent);
        } else {
            child->setParent(&parent, child->windowFlags());
        }
    } else {
        child->setParent(&parent);
    }
    return *child;
}

}  // namespace lilivy::ui
