// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <kddockwidgets/qtwidgets/views/MainWindow.h>

#include <memory>
#include <vector>

#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/viewport_grid.hpp"

class QAction;

namespace KDDockWidgets::QtWidgets {
class DockWidget;
}  // namespace KDDockWidgets::QtWidgets

namespace lilivy::ui {

class CommandPanel;

/// The application's main window, showing one document: a KDDockWidgets
/// main window with the viewport grid in its central area and three docks,
/// whose object names are `layers`, `properties` and `command`. The Layers
/// dock holds a `LayersPanel`, the Command dock a `CommandPanel`.
///
/// The Edit menu (object name `edit`) holds Undo and Redo (`undo`, `redo`):
/// Ctrl+Z, and both Ctrl+Y and Ctrl+Shift+Z, beside the platform's own keys.
/// It also holds Select All (`select_all`, the platform's key, Ctrl+A) and
/// Select None (`select_none`, Esc).
/// The View menu (`view`) holds an action per dock, `show_<name>`, that
/// closes the dock and opens it again where it was. An edit the document
/// refuses is reported in the status bar.
///
/// The viewports draw the document's visible objects. After every change to
/// it they are given the scene again, and read only the objects new to them
/// or changed (`Viewport::set_scene`). A click in a view picks an object
/// (`ui::pick`) and changes the document's selection by the keys held
/// (`select_mode`); the views highlight what is selected. A double-click,
/// which maximises a view or restores the grid, leaves the selection as it
/// was before its first click.
///
/// The window owns its docks. KDDockWidgets parents a dock to whichever
/// window shows it and leaves a closed dock without a parent, so Qt's
/// parent ownership cannot cover them: they are deleted here, before the
/// base class deletes the layout that holds the open ones.
///
/// Only one exists at a time: KDDockWidgets requires the window's and the
/// docks' names to be unique in the process.
class MainWindow final : public KDDockWidgets::QtWidgets::MainWindow {
    Q_OBJECT

public:
    /// `document` must outlive the window.
    explicit MainWindow(DocumentController& document);
    ~MainWindow() override;

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;
    MainWindow(MainWindow&&) = delete;
    MainWindow& operator=(MainWindow&&) = delete;

    /// The viewport grid in the central area, a child of the window.
    [[nodiscard]] ViewportGrid& viewports() const noexcept { return *grid_; }

private:
    void document_changed();

    DocumentController* document_;  // Not owned; outlives the window.
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> layers_;
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> properties_;
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> command_;
    // Children of the window, which owns them (Qt parent ownership).
    ViewportGrid* grid_;
    /// The Command dock's panel, which takes the clicks in the views while a
    /// command waits for picks.
    CommandPanel* commands_ = nullptr;
    QAction* undo_ = nullptr;
    QAction* redo_ = nullptr;
    /// The selection before the last click in a view, which a double-click
    /// puts back.
    std::vector<geometry::ObjectId> before_click_;
};

}  // namespace lilivy::ui
