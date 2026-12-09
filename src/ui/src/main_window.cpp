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
#include <QList>
#include <QMenu>
#include <QMenuBar>
#include <QSettings>
#include <QSize>
#include <QStatusBar>
#include <QString>
#include <QStringView>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/command_actions.hpp"
#include "lilivy/ui/command_catalogue.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/gumball.hpp"
#include "lilivy/ui/interchange.hpp"
#include "lilivy/ui/layers_panel.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/osnap.hpp"
#include "lilivy/ui/properties_panel.hpp"
#include "lilivy/ui/quick_commands_panel.hpp"
#include "lilivy/ui/recent_commands_panel.hpp"
#include "lilivy/ui/ribbon.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/status_toggles.hpp"
#include "lilivy/ui/view_area.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"

namespace lilivy::ui {
namespace {

using KDDockWidgets::QtWidgets::DockWidget;
using namespace Qt::StringLiterals;

// How long a refused edit's reason stays in the status bar.
constexpr int kMessageMilliseconds = 5000;

/// Whether the views draw the construction grid (Show Grid).
constexpr QStringView kGridVisibleKey = u"grid/visible";

/// A dock named `name` (its object name and its unique KDDockWidgets name),
/// titled `title`, still empty.
std::unique_ptr<DockWidget> make_dock(const QString& name, const QString& title) {
    auto dock = std::make_unique<DockWidget>(name);
    dock->setObjectName(name);
    dock->setTitle(title);
    return dock;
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
      quick_{make_dock(u"quick"_s, tr("Quick Commands"))},
      recent_{make_dock(u"recent"_s, tr("Recent"))},
      layers_{make_dock(u"layers"_s, tr("Layers"))},
      properties_{make_dock(u"properties"_s, tr("Properties"))},
      command_{make_dock(u"command"_s, tr("Command"))},
      area_{&make_child<ViewArea>(*this)},
      grid_{&area_->grid()} {
    setWindowTitle(tr("Lilivy Jewelry Studio"));
    setPersistentCentralWidget(area_);

    auto& panel = make_child<LayersPanel>(*layers_, document, icons_);
    layers_->setWidget(&panel);
    auto& properties = make_child<PropertiesPanel>(*properties_, document);
    properties_->setWidget(&properties);
    // The Command dock: the object snaps' row over the command line.
    auto& command_area = make_child<QWidget>(*command_);
    command_area.setObjectName(u"command_area"_s);
    auto& command_column = make_child<QVBoxLayout>(command_area);
    command_area.setLayout(&command_column);
    command_column.setContentsMargins(0, 0, 0, 0);
    auto& osnap = make_child<OsnapBar>(command_area);
    command_column.addWidget(&osnap);
    auto& commands = make_child<CommandPanel>(command_area, document, *grid_);
    command_column.addWidget(&commands);
    command_->setWidget(&command_area);
    commands_ = &commands;
    commands.set_snap_kinds(osnap.active_kinds());
    connect(&osnap, &OsnapBar::kinds_changed, &commands, &CommandPanel::set_snap_kinds);
    auto& actions = make_child<CommandActions>(*this, commands, document, icons_);
    connect(&actions, &CommandActions::triggered, this, &MainWindow::command_triggered);
    auto& quick = make_child<QuickCommandsPanel>(*quick_, actions);
    quick_->setWidget(&quick);
    auto& recent = make_child<RecentCommandsPanel>(*recent_, commands, actions);
    recent_->setWidget(&recent);
    // One fixed tool bar holds the ribbon: not movable, not floatable, and
    // not listed in the tool-bar menu, where it could be closed for good.
    auto& ribbon_bar = make_child<QToolBar>(*this);
    ribbon_bar.setObjectName(u"ribbon_bar"_s);
    ribbon_bar.setMovable(false);
    ribbon_bar.setFloatable(false);
    ribbon_bar.toggleViewAction()->setVisible(false);
    ribbon_bar.addWidget(&make_child<Ribbon>(ribbon_bar, actions));
    addToolBar(Qt::TopToolBarArea, &ribbon_bar);
    // The window owns the gumball (Qt parent ownership).
    auto& gumball = make_child<Gumball>(*this, document, *grid_, commands);
    connect(&gumball, &Gumball::refused, this, &MainWindow::report);
    // The status bar holds the toggles, and takes them over (Qt parent
    // ownership); they apply what the settings say at once.
    auto& toggles = make_child<StatusToggles>(*statusBar(), document, commands, osnap, gumball);
    statusBar()->addPermanentWidget(&toggles);
    // The Command dock goes in first, under the views; Quick and Layers,
    // added after it on either side, then run the window's full height,
    // Recent stands under Quick Commands and Properties under Layers.
    addDockWidget(command_.get(), KDDockWidgets::Location_OnBottom);
    // KDDockWidgets gives a side dock a share of the window, not its size
    // hint: Quick Commands asks for its own width, and its title bar sets a
    // floor under it.
    addDockWidget(quick_.get(), KDDockWidgets::Location_OnLeft, nullptr,
                  KDDockWidgets::InitialOption(QSize(quick.sizeHint().width(), 0)));
    addDockWidget(recent_.get(), KDDockWidgets::Location_OnBottom, quick_.get());
    addDockWidget(layers_.get(), KDDockWidgets::Location_OnRight);
    addDockWidget(properties_.get(), KDDockWidgets::Location_OnBottom, layers_.get());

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
    edit->addSeparator();
    // The Delete command's own action, which narrates in the log as a button
    // does: Del reaches it from the command line only when nothing is typed.
    // While a command waits, Del is not Edit > Delete anywhere: a Del meant
    // for the command (an edge to let go) must not cancel it and delete what
    // it works on. The menu item and the buttons still run it.
    if (QAction* delete_action = actions.action("delete"); delete_action != nullptr) {
        delete_action->setShortcut(QKeySequence::Delete);
        edit->addAction(delete_action);
        connect(
            &commands, &CommandPanel::waiting_changed, delete_action, [delete_action, &commands] {
                delete_action->setShortcut(commands.waiting() ? QKeySequence()
                                                              : QKeySequence(QKeySequence::Delete));
            });
    }

    QMenu* view = menuBar()->addMenu(tr("&View"));
    view->setObjectName(u"view"_s);
    add_toggle(*view, *quick_);
    add_toggle(*view, *recent_);
    add_toggle(*view, *layers_);
    add_toggle(*view, *properties_);
    add_toggle(*view, *command_);
    // The layouts of the view area, as the tabs under it choose them.
    view->addSeparator();
    for (const CommandDescriptor& command : kCommands) {
        if (QAction* layout = actions.action(command.name);
            command.name.starts_with("view ") && layout != nullptr) {
            view->addAction(layout);
        }
    }
    // One Show Grid for the menu and every view's title menu, kept in the
    // settings (`grid/visible`, on at first).
    view->addSeparator();
    QAction* show_grid = view->addAction(tr("Show &Grid"));
    show_grid->setObjectName(u"show_grid"_s);
    show_grid->setCheckable(true);
    show_grid->setChecked(QSettings{}.value(kGridVisibleKey, true).toBool());
    grid_->set_construction_grid(show_grid->isChecked());
    connect(show_grid, &QAction::toggled, grid_, [this](bool shown) {
        grid_->set_construction_grid(shown);
        QSettings{}.setValue(kGridVisibleKey, shown);
    });
    grid_->add_title_action(*show_grid);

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

void MainWindow::command_triggered() {
    // The prompt and every error of a command live in the Command dock.
    if (!command_->isOpen()) {
        command_->open();
    }
    // Open but behind another dock's tab, it is hidden all the same.
    command_->setAsCurrentTab();
    commands_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::report(const QString& message) {
    statusBar()->showMessage(message, kMessageMilliseconds);
}

}  // namespace lilivy::ui
