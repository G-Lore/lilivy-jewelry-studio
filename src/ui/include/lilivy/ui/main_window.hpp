// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <kddockwidgets/qtwidgets/views/MainWindow.h>

#include <QString>
#include <QtTypes>

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/print.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/icons.hpp"
#include "lilivy/ui/interchange.hpp"
#include "lilivy/ui/language.hpp"
#include "lilivy/ui/view_area.hpp"
#include "lilivy/ui/viewport_grid.hpp"

class QAction;
class QByteArray;
class QCloseEvent;
class QMenu;
class QMenuBar;

namespace KDDockWidgets::QtWidgets {
class DockWidget;
}  // namespace KDDockWidgets::QtWidgets

namespace lilivy::ui {

class CommandActions;
class CommandPanel;
class Gumball;
class PropertiesPanel;
class RenderStudio;
class TitleBar;
class ToolPanel;
struct BatchOrder;
struct StudioSettings;

/// The application's main window, showing one document: a KDDockWidgets
/// main window with the view area (`ViewArea`: the viewport grid over the
/// view tabs) in its central area and six docks,
/// whose object names are `quick`, `recent`, `layers`, `properties`,
/// `command` and `render`. Quick Commands (`QuickCommandsPanel`) over Recent
/// (`RecentCommandsPanel`) take the window's full height on the left, Layers
/// (`LayersPanel`) over Properties (`PropertiesPanel`) on the right, and the Command dock
/// (`CommandPanel`) stands under the views only. Render (`RenderPanel`) is
/// closed at first, and made when it is first opened; it opens at the far right, the window's full
/// height, from the View menu or when the `render` command runs, whose picture it shows. The ribbon
/// (`Ribbon`) is in one fixed tool bar at the top (`ribbon_bar`).
///
/// The ribbon's and Quick Commands' buttons show the actions of
/// `CommandActions`, one per command. One whose command has a form opens it in
/// the Properties dock (`ToolPanel`), in the place of the properties until it
/// closes, and its first field has the focus. Any other runs its command
/// through the command line; after it has, the Command dock is opened if it
/// was closed, and its line has the focus, where the command's prompt and
/// errors are.
///
/// The window draws its own frame (ADR030): a `TitleBar` over the ribbon
/// holds the menus, the title and the window's buttons. With `window/frame`
/// set to `system` (`draws_own_frame`), the system draws the frame and the
/// menus are in a plain menu bar under it. On Linux the window is frameless
/// and `WindowGrip` moves and resizes it, or, where the desktop refuses to,
/// it goes back to the system's frame as it stands.
///
/// The File menu (object name `file`) holds New (`new`, Ctrl+N), Open…
/// (`open`, Ctrl+O), Save (`save`, Ctrl+S) and Save As… (`save_as`,
/// Shift+Ctrl+S), which keep the design in a `.lilivy` file
/// (`geometry::save_document`, `load_document`); then Import (`import`),
/// which reads a STEP, STL or Rhino file into the document as a job on the
/// document's worker, and Export Selected and
/// Export All (`export_selected`, `export_all`), which write objects to one;
/// and Export for Printing… (`export_for_printing`), which asks for the
/// print deflection and a shrinkage allowance (`print_options`, a dialog)
/// before the file, writes it as a job on the document's worker, and shows
/// what it wrote in a message box (`print_report`, window-modal, opened
/// without waiting for it) when the job lands. Each asks for the file with a dialog, then calls
/// `open_from`, `save_to`, `import_from`, `export_to` or `print_to`. Save
/// asks only for a design never saved. They are menu actions, not commands.
///
/// The window's title is the design's file name, or "Untitled" before it has
/// one, then " — Lilivy"; while the document holds changes not saved
/// (`geometry::Document::is_clean`) the window is modified
/// (`isWindowModified`), which Qt shows as a `*` after the name. New, Open
/// and closing the window first ask whether to save such changes
/// (`unsaved_changes`, a `QMessageBox`), ending any gumball drag first: Save
/// (through Save As for a design never saved), Discard, or Cancel, which
/// keeps everything as it was. While a job runs (`DocumentController::busy`),
/// New, Open, Import, Export Selected and Export All refuse before any
/// dialog, and closing the window cancels the job and closes, asking as
/// ever, once it has ended.
/// The Edit menu (object name `edit`) holds Undo and Redo (`undo`, `redo`):
/// Ctrl+Z, and both Ctrl+Y and Ctrl+Shift+Z, beside the platform's own keys.
/// It also holds Select All (`select_all`, the platform's key, Ctrl+A) and
/// Select None (`select_none`), shown with Esc: the four are silent, unlike
/// their buttons, which narrate in the log. The key is the window's own
/// `escape` action, which cancels a waiting command, else a running job
/// (`CommandPanel::escape`), else closes the form that is open
/// (`ToolPanel`), else selects none. Delete is the `delete` command's own
/// action (`cmd_delete`, Del).
/// The View menu (`view`) holds an action per dock, `show_<name>`, that
/// closes the dock and opens it again where it was, and the actions of the
/// five `view …` commands, which set the view area's layout, then Show Grid
/// (`show_grid`), which every view's title menu shares: whether the views
/// draw the construction grid, kept in `QSettings` (`grid/visible`, on at
/// first). Its Theme menu (`theme`) holds an action per theme, `theme_<key>`,
/// one checked at a time, that changes the application to it (`set_theme`)
/// and keeps the choice (`ui/theme`). Its Language menu (`language`) holds
/// an action per language the program has, `language_<key>`, each by its own
/// name for itself: choosing one keeps it (`ui/language`) for the next start,
/// and asks (`restart_for_language`) whether to start again now. If so the
/// window closes, asking all that it asks on closing, and `restart_asked`
/// says so once it has.
/// The Command dock holds the object snaps' row (`OsnapBar`: the
/// kinds a clicked point may snap to) over the command line. An edit the
/// document refuses is reported in the status bar, which also holds the
/// modeling aids' switches, the cursor's coordinates and the current layer
/// (`StatusToggles`).
///
/// The viewports draw the document's visible objects. After every change to
/// it they are given the scene again, and read only the objects new to them
/// or changed (`Viewport::set_scene`); when another document takes the
/// place of the open one (`DocumentController::document_replaced`), they let
/// go of all they hold first, since its ids and revisions start again at 0
/// and could match the old ones. A click in a view picks an object
/// (`ui::pick`) and changes the document's selection by the keys held
/// (`select_mode`); the views highlight what is selected. A double-click,
/// which maximises a view or restores the grid, leaves the selection as it
/// was before its first click.
/// While something is selected and no command waits, the views draw a
/// gumball at its centre (`Gumball`): dragging a handle moves, turns or
/// scales the selection, as one undo step at the release.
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

    /// The central area: the viewport grid over the view tabs, a child of
    /// the window.
    [[nodiscard]] ViewArea& view_area() const noexcept { return *area_; }

    /// The viewport grid in the central area.
    [[nodiscard]] ViewportGrid& viewports() const noexcept { return *grid_; }

    /// Starts adding the objects of the STEP, STL or Rhino file at `path` to
    /// the document, as a job on the document's worker (ADR024): the layer
    /// table is copied here, and the file read, its objects made and meshed
    /// for display, by `ui::import_file` on the worker. When the job lands,
    /// it pushes them as one undo step and the status bar says how many,
    /// with what was left out or done to them ("Imported 1 object from
    /// ring.3dm (left out: 12 annotations, which are never imported)"); or the
    /// status bar says why not, and nothing was added. A cancel
    /// (`GeometryJobs::cancel`, Esc) adds nothing, however late, and the
    /// runner says so. What File > Import does once its dialog has a file.
    /// Returns whether the job started: refused at once, with the reason in
    /// the status bar, while another job runs or for what
    /// `ui::unimportable` refuses. A command that waits is ended before the
    /// job starts, as Esc ends it (`CommandPanel::escape`: a wait for gems
    /// on surfaces finishes, keeping what it placed), since it could make no
    /// edit while the job runs. Every note also goes to the Command log, one
    /// line each: the status bar quotes only the first few
    /// (`ui::import_summary`).
    bool import_from(const QString& path);

    /// Writes the selected objects, or all the document's objects, to the
    /// STEP or STL file at `path` (`ui::export_file`), and says what happened
    /// in the status bar; returns whether it was written. A `.3dm` file is
    /// written as a job on the document's worker instead (ADR026,
    /// `ui::exports_as_job`): what it writes is read here
    /// (`ui::export_objects`), its shapes isolated, the file written on the
    /// worker (`ui::export_rhino`) in a folder of its own beside `path`, and
    /// moved into place by the landing, as `print_to` writes; a cancel
    /// leaves the file that was there. A command that waits is ended before
    /// that job starts, as Esc ends it; returns whether the job started.
    /// What File > Export Selected and File > Export All do once their
    /// dialog has a file. Refused, with the reason in the status bar, while
    /// a job runs.
    bool export_to(const QString& path, bool selected_only);

    /// What Export for Printing hands what it wrote to, when its job lands.
    using PrintLanded = std::move_only_function<void(const PrintExport&)>;

    /// Starts writing the selected objects, or every solid of the document
    /// when none is selected (`PrintScope`), gems left out, to the STL file
    /// at `path` for a printer or a casting house, as a job on the
    /// document's worker (ADR024): what it prints is read here
    /// (`ui::print_order`), its shapes isolated, and the file written on the
    /// worker (`ui::print_shapes`, with `options`). When the job lands, the
    /// status bar says what was written, and `landed` is handed it; or the
    /// status bar says why not, and nothing was written. The worker writes
    /// the file in a folder of its own beside `path`, and the landing moves
    /// it into place: a cancel (`GeometryJobs::cancel`, Esc), however late,
    /// leaves the file that was at `path` as it was, and the runner says
    /// so. What File > Export for Printing does once its dialogs have the
    /// options and a file. Returns whether the job started: refused at
    /// once, with the reason in the status bar, while another job runs or
    /// for what `print_order` refuses.
    bool print_to(const QString& path, const geometry::PrintOptions& options,
                  PrintLanded landed = {});

    /// Starts a job, "Open", that reads the `.lilivy` file at `path`
    /// (`geometry::load_document`) into a document that takes the place of the
    /// open one (`DocumentController::replace_document`) when the job lands;
    /// fits the views to it, and says what happened in the status bar. A
    /// refusal, or a cancel (Esc), leaves the open document as it is. Ends a
    /// command that waits. What File > Open does once its
    /// dialog has a file, after any question about unsaved changes; asks
    /// none itself. A name with another extension than `.lilivy` (in any
    /// case), which Save could not write back to, is refused unread. Returns
    /// whether the job started.
    bool open_from(const QString& path);

    /// Writes the document to the `.lilivy` file at `path`
    /// (`geometry::save_document`), marks it saved, makes `path` the
    /// design's file, and says what happened in the status bar. What File >
    /// Save As does once its dialog has a file; returns whether it was
    /// written. A name with another extension than `.lilivy` (in any case)
    /// is refused, with nothing written.
    bool save_to(const QString& path);

    /// Opens the Render dock and starts a render (`RenderStudio::render`):
    /// what the `render` command does once its words are read. The Command
    /// log says what is rendered and how it ended, as the dock does. Returns
    /// whether it started.
    bool start_render(const StudioSettings& settings, const QString& file);

    /// As `start_render`, for a batch (`RenderStudio::render_batch`): what
    /// the `batch` and `turntable` commands do.
    bool start_batch(const StudioSettings& settings, const BatchOrder& order);

    /// What renders the design for the Render dock, a child of the window.
    [[nodiscard]] RenderStudio& render_studio() const noexcept { return *studio_; }

    /// The design's `.lilivy` file, or empty before it has one.
    [[nodiscard]] const QString& file_path() const noexcept { return path_; }

Q_SIGNALS:
    /// The window closed so that Lilivy starts again, in the language kept,
    /// and opens the design `file`, or none if it is empty.
    void restart_asked(const QString& file);

protected:
    /// Asks first about a render going on, which would be lost, and then about
    /// unsaved changes; Cancel to either keeps the window open, and no
    /// restart is asked for any more.
    void closeEvent(QCloseEvent* event) override;
    /// Gives the native messages about the frame to `frame_message`, if the
    /// window draws it.
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;

private:
    /// The menu bar the window's menus go in: that of our own title bar, where
    /// the window draws its frame, or else a plain one.
    [[nodiscard]] QMenuBar& add_menu_bar();
    /// Has the system draw the frame of the window as it stands, and leaves
    /// our bar the menus: once the system has refused to move or resize it.
    void leave_frame_to_system();
    /// Adds the Language menu to `view`.
    void add_language_menu(QMenu& view);
    /// Keeps `language` for the next start, and, if it is not the one shown,
    /// asks whether to start again now.
    void choose_language(Language language);
    void document_changed();
    /// Sets the window's title from the design's file and whether it is saved.
    void update_title();
    /// Whether the open document may be let go of: it is saved, or the user
    /// said to save it (and it was) or to discard its changes.
    [[nodiscard]] bool may_discard();
    /// Whether what Blender is doing may be ended: it does nothing, or the
    /// user said so.
    [[nodiscard]] bool may_end_render();
    /// Opens the Render dock, which has its panel and its place in the window
    /// from the first time on.
    void open_render();
    void choose_new();
    void choose_open();
    /// Saves to the design's file, or through Save As if it has none;
    /// returns whether it was written.
    bool save();
    bool choose_save_as();
    /// A job started or ended: what the window holds back while one runs.
    void busy_changed(bool busy);
    /// Ends a command that waits, as Esc ends it, before a job starts: while
    /// the job runs the command could finish no edit, and it would take the
    /// first Esc, which is the job's.
    void end_waiting_command();
    /// Puts `opened`, read from `path`, in the open document's place: the
    /// landing of `open_from`.
    void show_opened(const QString& path, geometry::Document opened);
    /// `export_to` for a `.3dm` name: the export of the objects `ids` as a
    /// job. Returns whether it started.
    bool export_in_job(const QString& path, std::span<const geometry::ObjectId> ids);
    void choose_import();
    void choose_export(bool selected_only);
    void choose_print();
    /// After a command's button ran it: opens the Command dock, if closed,
    /// and gives its line the focus.
    void command_triggered();
    /// Makes the form the buttons open, beside `properties` in its dock: one
    /// of the two shows. A form that is open closes with the dock.
    void add_form(PropertiesPanel& properties, const CommandActions& actions);
    /// Esc: ends the command that waits or the job that runs, else closes the
    /// form that is open, else selects nothing.
    void escape();
    /// The button of the command `name`, which has a form, was pressed: opens
    /// it in the Properties dock, opened too if it is closed, in the place of
    /// the properties until it closes.
    void open_form(const QString& name);
    void report(const QString& message);
    /// Enables Undo and Redo where the document has something to undo or
    /// redo and no job runs.
    void update_history_actions();
    /// While a job runs: says the document is busy and returns true. What
    /// New, Open and Import ask before any dialog.
    bool refuses_while_busy();
    /// The status bar's job row: the title, a progress bar and Cancel, shown
    /// while a job runs.
    void add_job_status();

    DocumentController* document_;  // Not owned; outlives the window.
    /// The icons the window's panels show. Before the docks, which hold
    /// panels that refer to it: it is destroyed after them.
    IconSet icons_;
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> quick_;
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> recent_;
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> layers_;
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> properties_;
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> command_;
    std::unique_ptr<KDDockWidgets::QtWidgets::DockWidget> render_;
    // Children of the window, which owns them (Qt parent ownership).
    ViewArea* area_;
    ViewportGrid* grid_;  // The area's.
    RenderStudio* studio_;
    TitleBar* title_bar_ = nullptr;     // Null where the system draws the frame.
    QAction* render_action_ = nullptr;  // The `render` command's.
    /// The Command dock's panel, which takes the clicks in the views while a
    /// command waits for picks.
    CommandPanel* commands_ = nullptr;
    /// The gumball, whose drag ends before a question about unsaved changes.
    Gumball* gumball_ = nullptr;
    /// The form in the Properties dock, while one is open.
    ToolPanel* tool_ = nullptr;
    QAction* undo_ = nullptr;
    QAction* redo_ = nullptr;
    /// Whether a Close was asked for while a job ran: the job is cancelled,
    /// and the window closes once it has ended.
    bool close_after_job_ = false;
    /// Whether the window is closing for Lilivy to start again.
    bool restarting_ = false;
    /// The design that the job "Open" reads, while it runs.
    std::optional<QString> opening_;
    /// What Lilivy is to open when it starts again: empty for what the window
    /// holds by then.
    QString reopened_;
    /// The design's `.lilivy` file, or empty before it has one.
    QString path_;
    /// The selection before the last click in a view, which a double-click
    /// puts back.
    std::vector<geometry::ObjectId> before_click_;
};

}  // namespace lilivy::ui
