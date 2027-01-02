// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/main_window.hpp"

#include <kddockwidgets/KDDockWidgets.h>
#include <kddockwidgets/qtwidgets/views/DockWidget.h>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QByteArray>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QList>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSize>
#include <QStatusBar>
#include <QString>
#include <QStringView>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>
#include <QWindow>
#include <Qt>
#include <QtGlobal>
#include <QtTypes>

#include <algorithm>
#include <expected>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "lilivy/core/colour.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/native.hpp"
#include "lilivy/geometry/print.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "lilivy/ui/command_actions.hpp"
#include "lilivy/ui/command_catalogue.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/decimal_spin_box.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/file_path.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/gumball.hpp"
#include "lilivy/ui/interchange.hpp"
#include "lilivy/ui/language.hpp"
#include "lilivy/ui/layers_panel.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/osnap.hpp"
#include "lilivy/ui/properties_panel.hpp"
#include "lilivy/ui/quick_commands_panel.hpp"
#include "lilivy/ui/recent_commands_panel.hpp"
#include "lilivy/ui/render_batch.hpp"
#include "lilivy/ui/render_panel.hpp"
#include "lilivy/ui/render_studio.hpp"
#include "lilivy/ui/ribbon.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/standard_layers.hpp"
#include "lilivy/ui/status_toggles.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "lilivy/ui/theme.hpp"
#include "lilivy/ui/title_bar.hpp"
#include "lilivy/ui/tool_panel.hpp"
#include "lilivy/ui/view_area.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "lilivy/ui/window_frame.hpp"
#include "lilivy/ui/window_grip.hpp"
#include "staged_file.hpp"
#include "window_frame_native.hpp"

namespace lilivy::ui {
namespace {

using detail::place_file;
using detail::staging_beside;
using KDDockWidgets::QtWidgets::DockWidget;
using namespace Qt::StringLiterals;

// How long a refused edit's reason stays in the status bar.
constexpr int kMessageMilliseconds = 5000;

// Export for Printing's options: the deflection in micrometres' steps, up
// to a tenth of a millimetre (coarser shows as facets on a jewel), and the
// shrinkage allowance in tenths of a per cent.
constexpr int kPrintDeflectionDecimals = 3;
constexpr double kCoarsestPrintDeflection = 0.1;
constexpr double kShrinkageStep = 0.1;
constexpr double kPercent = 100.0;

/// How wide the Render dock opens, in pixels.
constexpr int kRenderWidth = 320;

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

/// Why `path` cannot name a design's file, if its extension is not
/// `.lilivy` (in any case): the one name Open lists and Save writes.
std::optional<QString> not_a_design(const QString& path) {
    if (QFileInfo(path).suffix().compare(u"lilivy", Qt::CaseInsensitive) == 0) {
        return std::nullopt;
    }
    return MainWindow::tr("%1: a design is a .lilivy file").arg(shown_name(path));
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
      render_{make_dock(u"render"_s, tr("Render"))},
      area_{&make_child<ViewArea>(*this)},
      grid_{&area_->grid()},
      studio_{&make_child<RenderStudio>(*this, document, *grid_)} {
    setPersistentCentralWidget(area_);

    auto& panel = make_child<LayersPanel>(*layers_, document, icons_);
    layers_->setWidget(&panel);
    // The Properties dock: what is selected, or the form of a button.
    auto& properties_area = make_child<QWidget>(*properties_);
    properties_area.setObjectName(u"properties_area"_s);
    auto& properties_column = make_child<QVBoxLayout>(properties_area);
    properties_area.setLayout(&properties_column);
    properties_column.setContentsMargins(0, 0, 0, 0);
    auto& properties = make_child<PropertiesPanel>(properties_area, document);
    properties_column.addWidget(&properties);
    properties_->setWidget(&properties_area);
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
    add_form(properties, actions);
    properties_column.addWidget(tool_);
    auto& quick = make_child<QuickCommandsPanel>(*quick_, actions);
    quick_->setWidget(&quick);
    auto& recent = make_child<RecentCommandsPanel>(*recent_, commands, actions);
    recent_->setWidget(&recent);
    render_action_ = actions.action("render");
    connect(&commands, &CommandPanel::render_requested, this, &MainWindow::start_render);
    connect(&commands, &CommandPanel::batch_requested, this, &MainWindow::start_batch);
    connect(studio_, &RenderStudio::told, &commands, &CommandPanel::note);
    connect(studio_, &RenderStudio::blender_missing, &commands, &CommandPanel::note);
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
    gumball_ = &gumball;
    connect(&gumball, &Gumball::refused, this, &MainWindow::report);
    connect(tool_, &ToolPanel::opened, &gumball, &Gumball::stand_aside);
    connect(tool_, &ToolPanel::closed, &gumball, &Gumball::stand_back);
    // The status bar holds the toggles, and takes them over (Qt parent
    // ownership); they apply what the settings say at once.
    add_job_status();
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

    QMenuBar& menus = add_menu_bar();
    // The menu bar owns the menus, and the menus their actions (Qt parent
    // ownership, inside Qt).
    QMenu* file = menus.addMenu(tr("&File"));
    file->setObjectName(u"file"_s);
    QAction* new_action = file->addAction(tr("&New"));
    new_action->setObjectName(u"new"_s);
    new_action->setShortcuts(QKeySequence::New);
    connect(new_action, &QAction::triggered, this, &MainWindow::choose_new);
    QAction* open_action = file->addAction(tr("&Open..."));
    open_action->setObjectName(u"open"_s);
    open_action->setShortcuts(QKeySequence::Open);
    connect(open_action, &QAction::triggered, this, &MainWindow::choose_open);
    QAction* save_action = file->addAction(tr("&Save"));
    save_action->setObjectName(u"save"_s);
    save_action->setShortcuts(QKeySequence::Save);
    connect(save_action, &QAction::triggered, this, &MainWindow::save);
    QAction* save_as_action = file->addAction(tr("Save &As..."));
    save_as_action->setObjectName(u"save_as"_s);
    // Shift+Ctrl+S on every platform: `QKeySequence::SaveAs` has no key on
    // some.
    save_as_action->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    connect(save_as_action, &QAction::triggered, this, &MainWindow::choose_save_as);
    file->addSeparator();
    QAction* import_action = file->addAction(tr("&Import..."));
    import_action->setObjectName(u"import"_s);
    connect(import_action, &QAction::triggered, this, &MainWindow::choose_import);
    QAction* export_selected = file->addAction(tr("Export Se&lected..."));
    export_selected->setObjectName(u"export_selected"_s);
    connect(export_selected, &QAction::triggered, this, [this] { choose_export(true); });
    QAction* export_all = file->addAction(tr("E&xport All..."));
    export_all->setObjectName(u"export_all"_s);
    connect(export_all, &QAction::triggered, this, [this] { choose_export(false); });
    QAction* print_action = file->addAction(tr("Export for &Printing..."));
    print_action->setObjectName(u"export_for_printing"_s);
    connect(print_action, &QAction::triggered, this, &MainWindow::choose_print);

    QMenu* edit = menus.addMenu(tr("&Edit"));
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
    // Esc is shown beside Select None, which it is when nothing else
    // claims it; the key itself is the window's `escape` action below, so
    // that choosing the menu item only ever empties the selection.
    QAction* select_none =
        edit->addAction(tr("Select &None") + u'\t' +
                        QKeySequence(Qt::Key_Escape).toString(QKeySequence::NativeText));
    select_none->setObjectName(u"select_none"_s);
    connect(select_all, &QAction::triggered, document_, &DocumentController::select_all);
    connect(select_none, &QAction::triggered, document_, &DocumentController::select_none);
    // Esc: the command that waits, then the job that runs
    // (`CommandPanel::escape`), then the form that is open, then the
    // selection.
    auto& escape_key = make_child<QAction>(*this);
    escape_key.setObjectName(u"escape"_s);
    escape_key.setShortcut(QKeySequence(Qt::Key_Escape));
    addAction(&escape_key);
    connect(&escape_key, &QAction::triggered, this, &MainWindow::escape);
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

    QMenu* view = menus.addMenu(tr("&View"));
    view->setObjectName(u"view"_s);
    add_toggle(*view, *quick_);
    add_toggle(*view, *recent_);
    add_toggle(*view, *layers_);
    add_toggle(*view, *properties_);
    add_toggle(*view, *command_);
    // Not the dock's own action, which would open it floating the first time.
    QAction* show_render = view->addAction(tr("Render"));
    show_render->setObjectName(u"show_render"_s);
    show_render->setCheckable(true);
    connect(show_render, &QAction::triggered, this, [this](bool open) {
        if (open) {
            open_render();
        } else {
            render_->close();
        }
    });
    connect(render_.get(), &DockWidget::isOpenChanged, show_render, &QAction::setChecked);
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
    // The theme, applied at once and kept in the settings.
    QMenu* themes = view->addMenu(tr("&Theme"));
    themes->setObjectName(u"theme"_s);
    auto& one_theme = make_child<QActionGroup>(*this, nullptr);
    for (const Theme theme : kThemes) {
        QAction* choose = themes->addAction(theme_title(theme));
        choose->setObjectName(u"theme_"_s + theme_key(theme));
        choose->setCheckable(true);
        choose->setChecked(theme == current_theme());
        one_theme.addAction(choose);
        connect(choose, &QAction::triggered, this, [theme] {
            if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance())) {
                set_theme(*app, theme);
            }
            QSettings{}.setValue(kThemeSetting, theme_key(theme));
        });
    }
    add_language_menu(*view);

    // Another document's ids and revisions start again at 0: the views let
    // go of all they hold, so that `changed` reads the new one whole.
    connect(document_, &DocumentController::document_replaced, grid_,
            [this] { grid_->set_scene({}); });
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
                const auto picked = pick(current.model(), current.layers(), request);
                const SelectMode mode = select_mode(modifiers);
                if (!tool_->take_pick(picked, mode)) {
                    document_->select(picked, mode);
                }
            });
    // The first click of a double-click has changed the selection by then;
    // a double-click maximises or restores a view, and selects nothing.
    connect(grid_, &ViewportGrid::click_withdrawn, this, [this] {
        if (!commands_->withdraw_click()) {
            document_->set_selection(before_click_);
        }
    });
    connect(document_, &DocumentController::rejected, this, &MainWindow::report);
    connect(document_, &DocumentController::busy_changed, this, &MainWindow::busy_changed);
    document_changed();
}

// Out of line: DockWidget is incomplete in the header. The members delete the
// docks here, while the layout that holds the open ones still exists.
MainWindow::~MainWindow() = default;

void MainWindow::add_language_menu(QMenu& view) {
    QMenu* languages = view.addMenu(tr("&Language"));
    languages->setObjectName(u"language"_s);
    auto& one_language = make_child<QActionGroup>(*this, nullptr);
    for (const Language language : kLanguages) {
        if (!has_language(language)) {
            continue;
        }
        QAction* choose = languages->addAction(language_title(language));
        choose->setObjectName(u"language_"_s + language_key(language));
        choose->setCheckable(true);
        choose->setChecked(language == current_language());
        one_language.addAction(choose);
        connect(choose, &QAction::triggered, this, [this, language] { choose_language(language); });
    }
}

void MainWindow::choose_language(Language language) {
    QSettings{}.setValue(kLanguageSetting, language_key(language));
    if (language == current_language()) {
        return;
    }
    gumball_->cancel_drag();  // As in `may_discard`.
    QMessageBox question(
        QMessageBox::Question, tr("Language"),
        tr("Lilivy will be in %1 the next time it starts.").arg(language_title(language)),
        QMessageBox::NoButton, this);
    question.setObjectName(u"restart_for_language"_s);
    question.setInformativeText(tr("Restart it now? The design is opened again."));
    const auto* const restart = question.addButton(tr("Restart Now"), QMessageBox::AcceptRole);
    question.setEscapeButton(question.addButton(tr("Later"), QMessageBox::RejectRole));
    question.exec();
    if (question.clickedButton() == restart) {
        restarting_ = true;
        // The one being opened, if one is: closing cancels it.
        reopened_ = opening_.value_or(path_);
        close();
    }
}

QMenuBar& MainWindow::add_menu_bar() {
    // Only here is `menuBar()` called: it would replace our bar with an empty
    // menu bar.
    if (!draws_own_frame()) {
        return *menuBar();
    }
    title_bar_ = &make_child<TitleBar>(*this, *this, icons_);
    setMenuWidget(title_bar_);
#ifdef Q_OS_WIN
    // KDDockWidgets makes the native window before there is a bar to answer
    // for its frame, and Qt does not always make another.
    detail::measure_again(*this);
#else
    // Windows keeps its borders and moves the window by our bar itself
    // (`nativeEvent`); elsewhere all of the frame goes, and the grip asks.
    setWindowFlag(Qt::FramelessWindowHint);
    make_child<WindowGrip>(
        *this, *this, *title_bar_,
        SystemGrip{
            .move = [this] { return windowHandle()->startSystemMove(); },
            .resize = [this](Qt::Edges edges) { return windowHandle()->startSystemResize(edges); },
            .refused = [this] { leave_frame_to_system(); }});
#endif
    return title_bar_->menu_bar();
}

void MainWindow::leave_frame_to_system() {
    title_bar_->show_only_menus();
    // Told to the native window alone, which can change its frame as it is:
    // `setWindowFlag` would hide the window and make another.
    overrideWindowFlags(windowFlags() & ~Qt::WindowFlags(Qt::FramelessWindowHint));
    windowHandle()->setFlag(Qt::FramelessWindowHint, false);
    report(
        tr("The desktop does not move a window that draws its own frame: it draws the frame now"));
}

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
    update_history_actions();
    update_title();
}

void MainWindow::update_history_actions() {
    const geometry::Document& document = document_->document();
    undo_->setEnabled(!document_->busy() && document.can_undo());
    redo_->setEnabled(!document_->busy() && document.can_redo());
}

bool MainWindow::refuses_while_busy() {
    return document_->refuses_while_busy();  // `rejected` is reported.
}

void MainWindow::add_job_status() {
    auto& row = make_child<QWidget>(*statusBar());
    row.setObjectName(u"job_status"_s);
    auto& layout = make_child<QHBoxLayout>(row);
    row.setLayout(&layout);
    layout.setContentsMargins(0, 0, 0, 0);
    auto& title = make_child<QLabel>(row);
    title.setObjectName(u"job_title"_s);
    layout.addWidget(&title);
    auto& progress = make_child<QProgressBar>(row);
    progress.setObjectName(u"job_progress"_s);
    constexpr int kSteps = 1000;
    progress.setRange(0, kSteps);
    layout.addWidget(&progress);
    auto& cancel = make_child<QPushButton>(row);
    cancel.setObjectName(u"job_cancel"_s);
    cancel.setText(tr("Cancel"));
    layout.addWidget(&cancel);
    row.setVisible(false);
    statusBar()->addPermanentWidget(&row);

    GeometryJobs& jobs = document_->jobs();
    connect(&cancel, &QPushButton::clicked, &jobs, &GeometryJobs::cancel);
    connect(&jobs, &GeometryJobs::busy_changed, &row, [&row, &title, &progress, &jobs](bool busy) {
        title.setText(jobs.title());
        progress.setValue(0);
        row.setVisible(busy);
    });
    connect(&jobs, &GeometryJobs::progressed, &row,
            [&progress](const QString& /*title*/, double fraction) {
                progress.setValue(static_cast<int>(fraction * kSteps));
            });
}

void MainWindow::update_title() {
    const QString name = path_.isEmpty() ? tr("Untitled") : shown_name(path_);
    // Qt shows the placeholder as a `*` while the window is modified, and
    // the platform its own mark too (a dot in the close button on macOS).
    setWindowTitle(tr("%1[*] — Lilivy").arg(name));
    setWindowModified(!document_->document().is_clean());
    // Which names its pictures too.
    studio_->name_design(QFileInfo(shown_name(path_)).completeBaseName());
}

bool MainWindow::may_discard() {
    // The question, and the file dialog New or Open may show next, take the
    // mouse: a drag going on would never see its release, and run on,
    // unheld, after a Cancel.
    gumball_->cancel_drag();
    if (document_->document().is_clean()) {
        return true;
    }
    const QString name = path_.isEmpty() ? tr("Untitled") : shown_name(path_);
    QMessageBox question(QMessageBox::Warning, tr("Unsaved changes"),
                         tr("Save the changes to %1?").arg(name),
                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
    question.setObjectName(u"unsaved_changes"_s);
    question.setInformativeText(tr("Changes not saved are lost."));
    question.setDefaultButton(QMessageBox::Save);
    question.setEscapeButton(QMessageBox::Cancel);
    switch (question.exec()) {
        case QMessageBox::Save:
            return save();
        case QMessageBox::Discard:
            return true;
        default:
            return false;
    }
}

bool MainWindow::may_end_render() {
    // The document is free while Blender works, so nothing else says that
    // there is something to lose: hours of it, perhaps.
    const RenderStudio::Phase phase = studio_->phase();
    if (phase != RenderStudio::Phase::Rendering && phase != RenderStudio::Phase::Saving) {
        return true;
    }
    gumball_->cancel_drag();  // As in `may_discard`.
    const bool saving = phase == RenderStudio::Phase::Saving;
    QMessageBox question(QMessageBox::Warning, tr("Blender is at work"),
                         saving ? tr("Blender is saving the scene. Close all the same?")
                                : tr("A render is running. Close all the same?"),
                         QMessageBox::Close | QMessageBox::Cancel, this);
    question.setObjectName(u"render_running"_s);
    QString loss = tr("The picture will be lost.");
    if (saving) {
        loss = tr("The scene will not be saved.");
    } else if (studio_->in_batch()) {
        loss = tr("The pictures made stay in their folder; the rest are not made.");
    }
    question.setInformativeText(loss);
    question.setDefaultButton(QMessageBox::Cancel);
    question.setEscapeButton(QMessageBox::Cancel);
    return question.exec() == QMessageBox::Close;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    // A job's edit must not land in a document whose window is gone: the
    // job is cancelled, its edit dropped, and the window closes, asking
    // about unsaved changes as ever, once it has ended.
    if (document_->busy()) {
        if (!close_after_job_) {
            report(tr("Cancelling %1; the window closes once it has stopped")
                       .arg(document_->jobs().title()));
        }
        close_after_job_ = true;
        document_->jobs().cancel();
        event->ignore();
        return;
    }
    if (may_end_render() && may_discard()) {
        KDDockWidgets::QtWidgets::MainWindow::closeEvent(event);
    } else {
        event->ignore();
    }
    if (std::exchange(restarting_, false) && event->isAccepted()) {
        // Saved under another name as the window closed, it is that file.
        Q_EMIT this->restart_asked(reopened_.isEmpty() ? path_ : reopened_);
    }
}

bool MainWindow::nativeEvent(const QByteArray& type, void* message, qintptr* result) {
    if (title_bar_ != nullptr) {
        if (const auto answer = detail::frame_message(*this, *title_bar_, type, message)) {
            *result = *answer;
            return true;
        }
    }
    return KDDockWidgets::QtWidgets::MainWindow::nativeEvent(type, message, result);
}

void MainWindow::choose_new() {
    if (refuses_while_busy() || !may_discard()) {
        return;
    }
    // Before the replacement, whose `changed` sets the title; put back if
    // it is refused, so that a save never writes one design under
    // another's name.
    QString previous = std::exchange(path_, QString{});
    if (!document_->replace_document(new_document())) {
        path_ = std::move(previous);
    }
}

void MainWindow::choose_open() {
    if (refuses_while_busy() || !may_discard()) {
        return;
    }
    const QString path =
        QFileDialog::getOpenFileName(this, tr("Open"), {}, tr("Lilivy design (*.lilivy)"));
    if (!path.isEmpty()) {
        open_from(path);
    }
}

bool MainWindow::open_from(const QString& path) {
    if (refuses_while_busy()) {
        return false;
    }
    // A design opened under another name could never be saved back to it.
    if (const auto refused = not_a_design(path)) {
        report(*refused);
        return false;
    }
    end_waiting_command();
    const QPointer<MainWindow> window{this};
    // The job is given nothing of the open document, and every kernel object
    // of the one it lands it made itself (ADR024).
    const bool started = document_->jobs().start(
        tr("Open"), {},
        [path, window](std::span<const JobInput> /*inputs*/, const geometry::Interrupt& interrupt)
            -> std::expected<Landing, geometry::GeometryError> {
            auto loaded = geometry::load_document(to_path(path), kDisplayDeflection, interrupt);
            // A refusal is the landing's to say; a cancel, the runner's, which
            // then drops the landing.
            return Landing{[window, path, loaded = std::move(loaded)]() mutable {
                if (!window) {
                    return;
                }
                if (!loaded) {
                    window->report(translated(loaded.error().message));
                    return;
                }
                window->show_opened(path, *std::move(loaded));
            }};
        });
    if (started) {
        opening_ = path;
        report(tr("Opening %1… (Esc cancels)").arg(shown_name(path)));
    }
    return started;
}

void MainWindow::show_opened(const QString& path, geometry::Document opened) {
    // Before the replacement, whose `changed` sets the title; put back if
    // it is refused.
    QString previous = std::exchange(path_, path);
    if (!document_->replace_document(std::move(opened))) {
        path_ = std::move(previous);
        return;
    }
    grid_->zoom_extents();
    report(tr("Opened %1").arg(shown_name(path)));
}

bool MainWindow::save() { return path_.isEmpty() ? choose_save_as() : save_to(path_); }

bool MainWindow::choose_save_as() {
    // An opening puts its design in this one's place when it lands, under the
    // dialog too: what was then saved under the name chosen would be that one.
    if (opening_ && refuses_while_busy()) {
        return false;
    }
    gumball_->cancel_drag();  // The dialog takes the mouse (`may_discard`).
    QFileDialog dialog(this, tr("Save As"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilter(tr("Lilivy design (*.lilivy)"));
    // Appended to a name typed without it, before the dialog asks about
    // overwriting, so the question is about the file really written.
    dialog.setDefaultSuffix(u"lilivy"_s);
    if (!path_.isEmpty()) {
        dialog.selectFile(path_);
    }
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) {
        return false;
    }
    return save_to(dialog.selectedFiles().constFirst());
}

bool MainWindow::save_to(const QString& path) {
    // The dialog appends `.lilivy` only to a name with no extension: a
    // design written as `ring.step` would be hidden from Open and misread
    // by Import.
    if (const auto refused = not_a_design(path)) {
        report(*refused);
        return false;
    }
    // The message names the file, and says why: an I/O failure, or a
    // document the format cannot hold (a name or a count past its caps).
    if (auto saved = geometry::save_document(to_path(path), document_->document()); !saved) {
        report(translated(saved.error().message));
        return false;
    }
    document_->mark_clean();
    path_ = path;
    update_title();
    report(tr("Saved to %1").arg(shown_name(path)));
    return true;
}

void MainWindow::busy_changed(bool busy) {
    update_history_actions();
    if (busy) {
        return;
    }
    opening_.reset();  // Landed, refused or cancelled.
    if (std::exchange(close_after_job_, false)) {
        // Out of the job's landing, which this signal ends.
        QTimer::singleShot(0, this, [this] { close(); });
    }
}

void MainWindow::end_waiting_command() {
    if (commands_->waiting()) {
        commands_->escape();
    }
}

bool MainWindow::import_from(const QString& path) {
    if (refuses_while_busy()) {
        return false;
    }
    const core::LayerTable& layers = document_->document().layers();
    if (auto refusal = unimportable(layers, path)) {
        report(*refusal);
        return false;
    }
    end_waiting_command();
    const QPointer<MainWindow> window{this};
    const QString file = shown_name(path);
    // The layer table is copied here, on the UI thread, and the job reads
    // nothing else of the document: every shape it lands it made itself
    // (ADR024). No input is isolated, since none comes from the document.
    const bool started = document_->jobs().start(
        tr("Import"), {},
        [layers = core::LayerTable{layers}, path, file, window](
            std::span<const JobInput> /*inputs*/, const geometry::Interrupt& interrupt)
            -> std::expected<Landing, geometry::GeometryError> {
            auto imported = import_file(layers, path, interrupt);
            // A cancel is the runner's to say; a refusal, the status bar's,
            // as before the import was a job.
            if (!imported && interrupt.stopped()) {
                return std::unexpected{geometry::GeometryError{
                    .kind = geometry::GeometryErrorKind::Cancelled,
                    .message = core::phrase("Message", "the import was cancelled")}};
            }
            return Landing{[window, file, imported = std::move(imported)]() mutable {
                if (!window) {
                    return;
                }
                if (!imported) {
                    window->report(imported.error());
                    return;
                }
                // Checked here, against the document it lands on; its layers
                // were checked on the worker, against the same table.
                if (auto refusal = unsaveable(
                        window->document_->document().model().objects().size() + imported->objects,
                        0)) {
                    window->report(*refusal);
                    return;
                }
                if (!window->document_->push(std::move(imported->edit))) {
                    return;  // The controller has said why (`rejected`).
                }
                window->report(import_summary(imported->objects, imported->notes, file));
                // All of them, where they outlast the status bar's few seconds.
                for (const QString& note : imported->notes) {
                    window->commands_->note(tr("%1: %2").arg(file, note));
                }
            }};
        });
    if (started) {
        report(tr("Importing %1… (Esc cancels)").arg(file));
    }
    return started;
}

bool MainWindow::export_to(const QString& path, bool selected_only) {
    if (refuses_while_busy()) {
        return false;
    }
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
    if (exports_as_job(path)) {
        return export_in_job(path, ids);
    }
    if (auto written = export_file(document, ids, path); !written) {
        report(written.error());
        return false;
    }
    report(tr("Exported to %1").arg(shown_name(path)));
    return true;
}

bool MainWindow::export_in_job(const QString& path, std::span<const geometry::ObjectId> ids) {
    auto objects = export_objects(document_->document(), ids);
    if (!objects) {
        report(objects.error());
        return false;
    }
    // Copied here, on the UI thread, so that the job shares no kernel
    // object with the document (ADR024): each shape isolated in its input,
    // and the rest of each object, its name, layer and colour, held apart.
    std::vector<JobInput> inputs;
    inputs.reserve(objects->size());
    std::vector<geometry::ExportObject> labels;
    labels.reserve(objects->size());
    for (std::size_t index = 0; index < objects->size(); ++index) {
        geometry::ExportObject& object = (*objects)[index];
        auto shape = geometry::isolated(object.shape);
        if (!shape) {
            report(translated(shape.error().message));
            return false;
        }
        inputs.push_back({.id = ids[index], .shape = *shape, .mesh = {}});
        // Its shape the isolated one too, never the document's, which the
        // job must not hold; replaced on the worker by its input's own.
        object.shape = *std::move(shape);
        labels.push_back(std::move(object));
    }
    end_waiting_command();
    const QPointer<MainWindow> window{this};
    const QString file = shown_name(path);
    // Written in a folder of its own beside `path` and moved into place by
    // the landing, as Export for Printing writes (`print_to`): a cancel
    // leaves the file that was there.
    auto staging = staging_beside(path);
    if (staging == nullptr) {
        report(tr("%1: the file cannot be written").arg(file));
        return false;
    }
    const QString staged = staging->filePath(QFileInfo(path).fileName());
    const bool started = document_->jobs().start(
        tr("Export"), std::move(inputs),
        [labels = std::move(labels), path, staged, staging = std::move(staging), window, file](
            std::span<const JobInput> given, const geometry::Interrupt& interrupt) mutable
            -> std::expected<Landing, geometry::GeometryError> {
            for (std::size_t index = 0; index < labels.size() && index < given.size(); ++index) {
                labels[index].shape = given[index].shape;
            }
            auto written = export_rhino(labels, staged, interrupt);
            // A cancel is the runner's to say; a refusal, the status bar's.
            if (!written && written.error().kind == geometry::GeometryErrorKind::Cancelled) {
                return std::unexpected{written.error()};
            }
            return Landing{[window, file, path, staged, staging = std::move(staging),
                            written = std::move(written)]() mutable {
                const std::optional<QString> failure = place_file(written, staged, path);
                staging.reset();
                if (!window) {
                    return;
                }
                if (failure) {
                    window->report(*failure);
                    return;
                }
                QStringList notes;
                std::ranges::transform(written->renamed, std::back_inserter(notes), translated);
                window->report(with_notes(tr("Exported to %1").arg(file), notes));
                for (const QString& note : notes) {
                    window->commands_->note(tr("%1: %2").arg(file, note));
                }
            }};
        });
    if (started) {
        report(tr("Exporting to %1… (Esc cancels)").arg(file));
    }
    return started;
}

bool MainWindow::print_to(const QString& path, const geometry::PrintOptions& options,
                          PrintLanded landed) {
    if (refuses_while_busy()) {
        return false;
    }
    const geometry::Document& document = document_->document();
    std::vector<geometry::ObjectId> ids;
    PrintScope scope = PrintScope::Chosen;
    if (const auto selected = document_->selection().ids(); !selected.empty()) {
        ids.assign(selected.begin(), selected.end());
    } else {
        // A ring's rail and profile curves stay in a design: printing the
        // whole of it leaves them out rather than refusing.
        scope = PrintScope::Everything;
        std::ranges::transform(document.model().objects(), std::back_inserter(ids),
                               &geometry::Object::id);
    }
    if (ids.empty()) {
        report(tr("The document is empty"));
        return false;
    }
    auto order = print_order(document, ids, scope, path);
    if (!order) {
        report(order.error());
        return false;
    }
    // Copied here, on the UI thread, so that the job shares no kernel
    // object with the document (ADR024).
    std::vector<JobInput> inputs;
    inputs.reserve(order->ids.size());
    std::optional<QString> refusal;
    for (const geometry::ObjectId id : order->ids) {
        const auto object = document.model().object(id);
        if (!object) {
            refusal = tr("That object no longer exists.");  // `print_order` found it.
            break;
        }
        auto shape = geometry::isolated(object->get().shape);
        if (!shape) {
            refusal = translated(shape.error().message);
            break;
        }
        inputs.push_back({.id = id, .shape = *std::move(shape), .mesh = {}});
    }
    if (refusal) {
        report(*refusal);
        return false;
    }
    end_waiting_command();
    const QPointer<MainWindow> window{this};
    const QString file = shown_name(path);
    // The job writes the file under its own name in a folder of its own
    // beside it, and only the landing moves it over `path`: a cancel, which
    // drops the landing however late it comes, then leaves the file that
    // was there, and the folder goes with whatever holds it last.
    auto staging = staging_beside(path);
    if (staging == nullptr) {
        report(tr("%1: the file cannot be written").arg(file));
        return false;
    }
    const QString staged = staging->filePath(QFileInfo(path).fileName());
    const bool started = document_->jobs().start(
        tr("Export for Printing"), std::move(inputs),
        [order = *std::move(order), path, staged, staging = std::move(staging), options, window,
         file, landed = std::move(landed)](std::span<const JobInput> given,
                                           const geometry::Interrupt& interrupt) mutable
            -> std::expected<Landing, geometry::GeometryError> {
            std::vector<geometry::Shape> shapes;
            shapes.reserve(given.size());
            std::ranges::transform(given, std::back_inserter(shapes), &JobInput::shape);
            auto printed = print_shapes(shapes, order, staged, options, interrupt);
            // A cancel is the runner's to say; a refusal, the status bar's,
            // as before the export was a job.
            if (!printed && printed.error().kind == geometry::GeometryErrorKind::Cancelled) {
                return std::unexpected{printed.error()};
            }
            return Landing{[window, file, path, staged, staging = std::move(staging),
                            printed = std::move(printed), landed = std::move(landed)]() mutable {
                const std::optional<QString> failure = place_file(printed, staged, path);
                staging.reset();
                if (!window) {
                    return;
                }
                if (failure) {
                    window->report(*failure);
                    return;
                }
                window->report(tr("Exported for printing to %1").arg(file));
                if (landed) {
                    landed(*printed);
                }
            }};
        });
    if (started) {
        report(tr("Exporting for printing to %1… (Esc cancels)").arg(file));
    }
    return started;
}

void MainWindow::open_render() {
    // Made and given its place here, not as the window starts: most windows
    // never open it, and it costs a sixth of what a window does.
    if (render_->widget() == nullptr && render_action_ != nullptr) {
        auto& panel = make_child<RenderPanel>(*render_, *studio_, *render_action_);
        render_->setWidget(&panel);
        connect(&panel, &RenderPanel::command_asked, this, [this](const QString& line) {
            commands_->run(line);
            command_triggered();
        });
        addDockWidget(render_.get(), KDDockWidgets::Location_OnRight, nullptr,
                      KDDockWidgets::InitialOption(QSize(kRenderWidth, 0)));
    }
    if (!render_->isOpen()) {
        render_->open();
    }
    render_->setAsCurrentTab();
}

bool MainWindow::start_render(const StudioSettings& settings, const QString& file) {
    open_render();  // First: it is where the picture appears, or why there is none.
    return studio_->render(settings, file);
}

bool MainWindow::start_batch(const StudioSettings& settings, const BatchOrder& order) {
    open_render();
    return studio_->render_batch(settings, order);
}

void MainWindow::choose_import() {
    if (refuses_while_busy()) {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Import"), {}, tr("STEP, STL or Rhino (*.step *.stp *.stl *.3dm);;All files (*)"));
    if (!path.isEmpty()) {
        import_from(path);
    }
}

void MainWindow::choose_export(bool selected_only) {
    if (refuses_while_busy()) {
        return;
    }
    const QString step = tr("STEP (*.step *.stp)");
    const QString stl = tr("STL (*.stl)");
    const QString rhino = tr("Rhino 3DM (*.3dm)");
    QFileDialog dialog(this, selected_only ? tr("Export Selected") : tr("Export All"));
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setFileMode(QFileDialog::AnyFile);
    dialog.setNameFilters({step, stl, rhino});
    // The dialog appends the chosen filter's extension to a name typed
    // without one before it asks about overwriting, so the question is
    // asked about the file that will really be written.
    dialog.setDefaultSuffix(u"step"_s);
    connect(&dialog, &QFileDialog::filterSelected, &dialog,
            [&dialog, stl, rhino](const QString& filter) {
                QString suffix = u"step"_s;
                if (filter == stl) {
                    suffix = u"stl"_s;
                } else if (filter == rhino) {
                    suffix = u"3dm"_s;
                }
                dialog.setDefaultSuffix(suffix);
            });
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) {
        return;
    }
    export_to(dialog.selectedFiles().constFirst(), selected_only);
}

void MainWindow::choose_print() {
    if (refuses_while_busy()) {
        return;  // Before the dialogs, as every export.
    }
    gumball_->cancel_drag();  // The dialogs take the mouse.
    QDialog dialog(this);
    dialog.setObjectName(u"print_options"_s);
    dialog.setWindowTitle(tr("Export for Printing"));
    auto& form = make_child<QFormLayout>(dialog);
    dialog.setLayout(&form);
    auto& deflection = make_child<DecimalSpinBox>(dialog);
    deflection.setObjectName(u"print_deflection"_s);
    deflection.setDecimals(kPrintDeflectionDecimals);
    deflection.setRange(geometry::kDeflectionFloor.value(), kCoarsestPrintDeflection);
    deflection.setSingleStep(geometry::kDeflectionFloor.value());
    deflection.setValue(geometry::kPrintDeflection.value());
    deflection.setSuffix(tr(" mm"));
    form.addRow(tr("Deflection:"), &deflection);
    auto& shrinkage = make_child<DecimalSpinBox>(dialog);
    shrinkage.setObjectName(u"print_shrinkage"_s);
    shrinkage.setDecimals(1);
    shrinkage.setRange(0.0, geometry::kMaxShrinkage * kPercent);
    shrinkage.setSingleStep(kShrinkageStep);
    shrinkage.setValue(0.0);  // Typed per export (owner answer Q5).
    shrinkage.setSuffix(tr(" %"));
    form.addRow(tr("Shrinkage allowance:"), &shrinkage);
    auto& unite = make_child<QCheckBox>(dialog, tr("Unite overlapping parts"));
    unite.setObjectName(u"print_unite"_s);
    unite.setChecked(false);  // A union changes the part (owner answer Q6).
    unite.setToolTip(
        tr("Parts that overlap are refused unless united into one in the file; "
           "the design is left as it is"));
    form.addRow(&unite);
    auto& buttons = make_child<QDialogButtonBox>(dialog);
    buttons.setStandardButtons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form.addRow(&buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    geometry::PrintOptions options;
    options.deflection = core::Millimetres{deflection.value()};
    options.shrinkage = shrinkage.value() / kPercent;
    options.unite_overlaps = unite.isChecked();

    QFileDialog files(this, tr("Export for Printing"));
    files.setAcceptMode(QFileDialog::AcceptSave);
    files.setFileMode(QFileDialog::AnyFile);
    files.setNameFilter(tr("STL (*.stl)"));
    files.setDefaultSuffix(u"stl"_s);
    if (files.exec() != QDialog::Accepted || files.selectedFiles().isEmpty()) {
        return;
    }
    // The status bar says why, if it does not start or is refused. Shown
    // when the job lands, opened rather than run (window-modal, but not
    // waited for): the landing returns at once.
    print_to(files.selectedFiles().constFirst(), options, [this](const PrintExport& printed) {
        const QString title = tr("Export for Printing");
        const QString summary = print_summary(printed);
        auto& shown = make_child<QMessageBox>(*this, QMessageBox::Information, title, summary,
                                              QMessageBox::Ok);
        shown.setObjectName(u"print_report"_s);
        shown.setAttribute(Qt::WA_DeleteOnClose);
        shown.open();
    });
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

void MainWindow::add_form(PropertiesPanel& properties, const CommandActions& actions) {
    tool_ = &make_child<ToolPanel>(*properties.parentWidget(), *commands_, actions, *document_);
    // Hidden rather than on a stack of pages, which would keep the dock as
    // wide and as high as the larger of the two asks for.
    tool_->hide();
    connect(&actions, &CommandActions::form_asked, this, &MainWindow::open_form);
    // Out of sight for good it would go on taking the clicks in the views.
    connect(properties_.get(), &DockWidget::isOpenChanged, tool_, [this](bool open) {
        if (!open) {
            tool_->close_form();
        }
    });
    connect(tool_, &ToolPanel::opened, &properties, [this, &properties] {
        properties.hide();
        tool_->show();
    });
    connect(tool_, &ToolPanel::closed, &properties, [this, &properties] {
        // The focus goes where a typed command leaves it, not to whatever
        // comes after a field that hides.
        const QWidget* const focus = QApplication::focusWidget();
        const bool focused = focus == tool_ || tool_->isAncestorOf(focus);
        tool_->hide();
        properties.show();
        if (focused) {
            commands_->setFocus(Qt::OtherFocusReason);
        }
    });
}

void MainWindow::escape() {
    if (commands_->escape()) {
        return;
    }
    if (tool_->is_open()) {
        tool_->close_form();
    } else {
        document_->select_none();
    }
}

void MainWindow::open_form(const QString& name) {
    // As a button that runs its command does: one that waits is cancelled, or
    // the clicks in the views would still be its.
    if (commands_->waiting()) {
        commands_->escape();
    }
    if (!properties_->isOpen()) {
        properties_->open();
    }
    properties_->setAsCurrentTab();
    tool_->open_form(name.toStdString());
}

void MainWindow::report(const QString& message) {
    statusBar()->showMessage(message, kMessageMilliseconds);
}

}  // namespace lilivy::ui
