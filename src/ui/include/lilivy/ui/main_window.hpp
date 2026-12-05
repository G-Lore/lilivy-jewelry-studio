// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <kddockwidgets/qtwidgets/views/MainWindow.h>

#include <memory>

class QWidget;

namespace KDDockWidgets::QtWidgets {
class DockWidget;
}  // namespace KDDockWidgets::QtWidgets

namespace lilivy::ui {

/// The application's main window: a KDDockWidgets main window with a central
/// area and three docks, whose object names are `layers`, `properties` and
/// `command`. The View menu (object name `view`) holds an action per dock,
/// `show_<name>`, that closes the dock and opens it again where it was.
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
    MainWindow();
    ~MainWindow() override;

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;
    MainWindow(MainWindow&&) = delete;
    MainWindow& operator=(MainWindow&&) = delete;

    /// Shows `widget` in the central area, which the docks surround. The
    /// window adopts it (Qt parent ownership): create it with
    /// `make_child<T>(window)`, and never delete it yourself.
    void set_central(QWidget& widget);

private:
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> layers_;
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> properties_;
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> command_;
};

}  // namespace lilivy::ui
