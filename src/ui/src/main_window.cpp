// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/main_window.hpp"

#include <kddockwidgets/KDDockWidgets.h>
#include <kddockwidgets/qtwidgets/views/DockWidget.h>

#include <QAction>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QString>
#include <QWidget>

#include <memory>

#include "lilivy/ui/make_child.hpp"

namespace lilivy::ui {
namespace {

using KDDockWidgets::QtWidgets::DockWidget;
using namespace Qt::StringLiterals;

/// A dock named `name` (its object name and its unique KDDockWidgets name),
/// titled `title`, holding a placeholder until a later milestone fills it.
std::unique_ptr<DockWidget> make_dock(const QString& name, const QString& title) {
    auto dock = std::make_unique<DockWidget>(name);
    dock->setObjectName(name);
    dock->setTitle(title);
    auto& placeholder = make_child<QLabel>(*dock, title);
    placeholder.setAlignment(Qt::AlignCenter);
    dock->setWidget(&placeholder);
    return dock;
}

/// Adds the dock's open/close action to `menu`, under `show_<name>`.
void add_toggle(QMenu& menu, const DockWidget& dock) {
    QAction* toggle = dock.toggleAction();
    toggle->setObjectName(u"show_"_s + dock.objectName());
    menu.addAction(toggle);
}

}  // namespace

MainWindow::MainWindow()
    : KDDockWidgets::QtWidgets::MainWindow(u"lilivy"_s,
                                           KDDockWidgets::MainWindowOption_HasCentralWidget),
      layers_{make_dock(u"layers"_s, tr("Layers"))},
      properties_{make_dock(u"properties"_s, tr("Properties"))},
      command_{make_dock(u"command"_s, tr("Command"))} {
    setWindowTitle(tr("Lilivy Jewelry Studio"));

    addDockWidget(layers_.get(), KDDockWidgets::Location_OnLeft);
    addDockWidget(properties_.get(), KDDockWidgets::Location_OnRight);
    addDockWidget(command_.get(), KDDockWidgets::Location_OnBottom);

    // The menu bar owns the menu (Qt parent ownership, inside Qt).
    QMenu* view = menuBar()->addMenu(tr("&View"));
    view->setObjectName(u"view"_s);
    add_toggle(*view, *layers_);
    add_toggle(*view, *properties_);
    add_toggle(*view, *command_);
}

// Out of line: DockWidget is incomplete in the header. The members delete the
// docks here, while the layout that holds the open ones still exists.
MainWindow::~MainWindow() = default;

void MainWindow::set_central(QWidget& widget) { setPersistentCentralWidget(&widget); }

}  // namespace lilivy::ui
