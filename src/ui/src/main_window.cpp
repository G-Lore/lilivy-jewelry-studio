// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/main_window.hpp"

#include <kddockwidgets/KDDockWidgets.h>
#include <kddockwidgets/qtwidgets/views/DockWidget.h>

#include <QAction>
#include <QColor>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeySequence>
#include <QLabel>
#include <QList>
#include <QMenu>
#include <QMenuBar>
#include <QStatusBar>
#include <QString>
#include <QWidget>

#include <algorithm>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/gumball.hpp"
#include "lilivy/ui/interchange.hpp"
#include "lilivy/ui/layers_panel.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/osnap.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"

namespace lilivy::ui {
namespace {

using KDDockWidgets::QtWidgets::DockWidget;
using namespace Qt::StringLiterals;

// How long a refused edit's reason stays in the status bar.
constexpr int kMessageMilliseconds = 5000;

/// A dock named `name` (its object name and its unique KDDockWidgets name),
/// titled `title`, still empty.
std::unique_ptr<DockWidget> make_dock(const QString& name, const QString& title) {
    auto dock = std::make_unique<DockWidget>(name);
    dock->setObjectName(name);
    dock->setTitle(title);
    return dock;
}

/// Fills `dock` with a placeholder, until a later milestone fills it.
void hold_place(DockWidget& dock) {
    auto& placeholder = make_child<QLabel>(dock, dock.title());
    placeholder.setAlignment(Qt::AlignCenter);
    dock.setWidget(&placeholder);
}

/// Adds the dock's open/close action to `menu`, under `show_<name>`.
void add_toggle(QMenu& menu, const DockWidget& dock) {
    QAction* toggle = dock.toggleAction();
    toggle->setObjectName(u"show_"_s + dock.objectName());
    menu.addAction(toggle);
}

/// The platform's redo keys, with Ctrl+Y and Ctrl+Shift+Z added where the
/// platform lacks either: both are what CAD users expect, on every system.
QList<QKeySequence> redo_keys() {
    QList<QKeySequence> keys = QKeySequence::keyBindings(QKeySequence::Redo);
    for (const QKeySequence& wanted :
         {QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)}) {
        if (!keys.contains(wanted)) {
            keys.append(wanted);
        }
    }
    return keys;
}

}  // namespace

MainWindow::MainWindow(DocumentController& document)
    : KDDockWidgets::QtWidgets::MainWindow(u"lilivy"_s,
                                           KDDockWidgets::MainWindowOption_HasCentralWidget),
      document_{&document},
      layers_{make_dock(u"layers"_s, tr("Layers"))},
      properties_{make_dock(u"properties"_s, tr("Properties"))},
      command_{make_dock(u"command"_s, tr("Command"))},
      grid_{&make_child<ViewportGrid>(*this)} {
    setWindowTitle(tr("Lilivy Jewelry Studio"));
    setPersistentCentralWidget(grid_);

    auto& panel = make_child<LayersPanel>(*layers_, document, icons_);
    layers_->setWidget(&panel);
    hold_place(*properties_);
    auto& commands = make_child<CommandPanel>(*command_, document, *grid_);
    command_->setWidget(&commands);
    commands_ = &commands;
    // The window owns the gumball (Qt parent ownership).
    auto& gumball = make_child<Gumball>(*this, document, *grid_, commands);
    connect(&gumball, &Gumball::refused, this, &MainWindow::report);
    // The status bar holds the bar, and takes it over (Qt parent ownership).
    auto& osnap = make_child<OsnapBar>(*statusBar());
    statusBar()->addPermanentWidget(&osnap);
    commands.set_snap_kinds(osnap.kinds());
    connect(&osnap, &OsnapBar::kinds_changed, &commands, &CommandPanel::set_snap_kinds);
    addDockWidget(layers_.get(), KDDockWidgets::Location_OnLeft);
    addDockWidget(properties_.get(), KDDockWidgets::Location_OnRight);
    addDockWidget(command_.get(), KDDockWidgets::Location_OnBottom);

    // The menu bar owns the menus, and the menus their actions (Qt parent
    // ownership, inside Qt).
    QMenu* file = menuBar()->addMenu(tr("&File"));
    file->setObjectName(u"file"_s);
    QAction* import_action = file->addAction(tr("&Import..."));
    import_action->setObjectName(u"import"_s);
    connect(import_action, &QAction::triggered, this, &MainWindow::choose_import);
    QAction* export_selected = file->addAction(tr("Export &Selected..."));
    export_selected->setObjectName(u"export_selected"_s);
    connect(export_selected, &QAction::triggered, this, [this] { choose_export(true); });
    QAction* export_all = file->addAction(tr("Export &All..."));
    export_all->setObjectName(u"export_all"_s);
    connect(export_all, &QAction::triggered, this, [this] { choose_export(false); });

    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    edit->setObjectName(u"edit"_s);
    undo_ = edit->addAction(tr("&Undo"));
    undo_->setObjectName(u"undo"_s);
    undo_->setShortcuts(QKeySequence::Undo);
    redo_ = edit->addAction(tr("&Redo"));
    redo_->setObjectName(u"redo"_s);
    redo_->setShortcuts(redo_keys());
    connect(undo_, &QAction::triggered, document_, &DocumentController::undo);
    connect(redo_, &QAction::triggered, document_, &DocumentController::redo);
    edit->addSeparator();
    QAction* select_all = edit->addAction(tr("Select &All"));
    select_all->setObjectName(u"select_all"_s);
    select_all->setShortcuts(QKeySequence::SelectAll);
    QAction* select_none = edit->addAction(tr("Select &None"));
    select_none->setObjectName(u"select_none"_s);
    select_none->setShortcut(QKeySequence(Qt::Key_Escape));
    connect(select_all, &QAction::triggered, document_, &DocumentController::select_all);
    connect(select_none, &QAction::triggered, document_, &DocumentController::select_none);

    QMenu* view = menuBar()->addMenu(tr("&View"));
    view->setObjectName(u"view"_s);
    add_toggle(*view, *layers_);
    add_toggle(*view, *properties_);
    add_toggle(*view, *command_);

    connect(document_, &DocumentController::changed, this, &MainWindow::document_changed);
    connect(document_, &DocumentController::selection_changed, this,
            [this] { grid_->set_highlighted(document_->selection().ids()); });
    connect(grid_, &ViewportGrid::clicked, this,
            [this](const PickRequest& request, Qt::KeyboardModifiers modifiers) {
                // A command that waits for picks takes the click instead.
                if (commands_->take_click(request)) {
                    return;
                }
                const auto ids = document_->selection().ids();
                before_click_.assign(ids.begin(), ids.end());
                const geometry::Document& current = document_->document();
                document_->select(pick(current.model(), current.layers(), request),
                                  select_mode(modifiers));
            });
    // The first click of a double-click has changed the selection by then;
    // a double-click maximises or restores a view, and selects nothing.
    connect(grid_, &ViewportGrid::click_withdrawn, this, [this] {
        if (!commands_->withdraw_click()) {
            document_->set_selection(before_click_);
        }
    });
    connect(document_, &DocumentController::rejected, this, &MainWindow::report);
    document_changed();
}

// Out of line: DockWidget is incomplete in the header. The members delete the
// docks here, while the layout that holds the open ones still exists.
MainWindow::~MainWindow() = default;

void MainWindow::document_changed() {
    const geometry::Document& document = document_->document();
    const std::vector<geometry::DisplayItem> items =
        document.model().visible_items(document.layers());
    std::vector<SceneItem> scene;
    scene.reserve(items.size());
    // The items refer to the model's meshes and edges, which the views read
    // (only those new to them, or changed) before set_scene returns.
    std::ranges::transform(items, std::back_inserter(scene), [](const geometry::DisplayItem& item) {
        return SceneItem{.id = item.id,
                         .revision = item.revision,
                         .mesh = item.mesh,
                         .edges = item.edges,
                         .colour = QColor(item.colour.red, item.colour.green, item.colour.blue)};
    });
    grid_->set_scene(scene);
    undo_->setEnabled(document.can_undo());
    redo_->setEnabled(document.can_redo());
}

bool MainWindow::import_from(const QString& path) {
    auto imported = import_file(document_->document(), path);
    if (!imported) {
        report(imported.error());
        return false;
    }
    if (!document_->push(std::move(imported->edit))) {
        return false;  // The controller has said why (`rejected`).
    }
    const QString name = QFileInfo(path).fileName();
    report(imported->objects == 1
               ? tr("Imported 1 object from %1").arg(name)
               : tr("Imported %1 objects from %2").arg(imported->objects).arg(name));
    return true;
}

bool MainWindow::export_to(const QString& path, bool selected_only) {
    const geometry::Document& document = document_->document();
    std::vector<geometry::ObjectId> ids;
    if (selected_only) {
        const auto selected = document_->selection().ids();
        ids.assign(selected.begin(), selected.end());
    } else {
        std::ranges::transform(document.model().objects(), std::back_inserter(ids),
                               &geometry::Object::id);
    }
    if (ids.empty()) {
        report(selected_only ? tr("Nothing is selected") : tr("The document is empty"));
        return false;
    }
    if (auto written = export_file(document, ids, path); !written) {
        report(written.error());
        return false;
    }
    report(tr("Exported to %1").arg(QFileInfo(path).fileName()));
    return true;
}

void MainWindow::choose_import() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Import"), {}, tr("STEP or STL (*.step *.stp *.stl);;All files (*)"));
    if (!path.isEmpty()) {
        import_from(path);
    }
}

void MainWindow::choose_export(bool selected_only) {
    const QString step = tr("STEP (*.step *.stp)");
    const QString stl = tr("STL (*.stl)");
    QFileDialog dialog(this, selected_only ? tr("Export Selected") : tr("Export All"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilters({step, stl});
    // The dialog appends the chosen filter's extension to a name typed
    // without one before it asks about overwriting, so the question is
    // asked about the file that will really be written.
    dialog.setDefaultSuffix(u"step"_s);
    connect(&dialog, &QFileDialog::filterSelected, &dialog, [&dialog, stl](const QString& filter) {
        dialog.setDefaultSuffix(filter == stl ? u"stl"_s : u"step"_s);
    });
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) {
        return;
    }
    export_to(dialog.selectedFiles().constFirst(), selected_only);
}

void MainWindow::report(const QString& message) {
    statusBar()->showMessage(message, kMessageMilliseconds);
}

}  // namespace lilivy::ui
