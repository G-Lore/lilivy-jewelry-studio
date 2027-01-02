// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/main_window.hpp"

#include <kddockwidgets/qtwidgets/views/DockWidget.h>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QObject>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPointer>
#include <QRect>
#include <QScopeGuard>
#include <QSettings>
#include <QStatusBar>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QWidget>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <numbers>
#include <optional>
#include <stop_token>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/colour.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interchange.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/native.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/print.hpp"
#include "lilivy/geometry/ring.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/file_path.hpp"
#include "lilivy/ui/gumball.hpp"
#include "lilivy/ui/interchange.hpp"
#include "lilivy/ui/layer_colours.hpp"
#include "lilivy/ui/layers_panel.hpp"
#include "lilivy/ui/osnap.hpp"
#include "lilivy/ui/properties_panel.hpp"
#include "lilivy/ui/render_studio.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/theme.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"
#include "wait_for_job.hpp"
#include "window_steps.hpp"

namespace lilivy::ui::test {
namespace {

using KDDockWidgets::QtWidgets::DockWidget;
using namespace Qt::StringLiterals;

// A cube of `side` millimetres.
geometry::Shape box(double side) {
    auto made = geometry::make_box(core::Millimetres{side}, core::Millimetres{side},
                                   core::Millimetres{side});
    if (!made) {
        qFatal("Cannot make a box");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return *std::move(made);
}

// The action whose object name is `name` in the menu named `menu_name`, or null.
QAction* menu_action(const MainWindow& window, const QString& menu_name, const QString& name) {
    const auto* menu = window.findChild<QMenu*>(menu_name);
    if (menu == nullptr) {
        return nullptr;
    }
    for (QAction* action : menu->actions()) {
        if (action->objectName() == name) {
            return action;
        }
    }
    return nullptr;
}

// Answers the unsaved-changes question (`unsaved_changes`) with `button`
// once it is asked; `asked` says whether it was. It is modal, so its
// `exec` runs the event loop that runs the timer.
class Answer final {
public:
    explicit Answer(QMessageBox::StandardButton button) {
        QObject::connect(&timer_, &QTimer::timeout, &timer_, [this, button] {
            auto* question = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (question == nullptr || question->objectName() != u"unsaved_changes"_s) {
                return;
            }
            asked_ = true;
            timer_.stop();
            question->button(button)->click();
        });
        timer_.start(kAnswerMilliseconds);
    }
    ~Answer() = default;
    Answer(const Answer&) = delete;
    Answer& operator=(const Answer&) = delete;
    Answer(Answer&&) = delete;
    Answer& operator=(Answer&&) = delete;

    [[nodiscard]] bool asked() const noexcept { return asked_; }

private:
    static constexpr int kAnswerMilliseconds = 10;
    QTimer timer_;
    bool asked_ = false;
};

// Adds a cube of `side` millimetres to the current layer of `document`.
void add_cube(DocumentController& document, double side) {
    auto add = geometry::Edit::add_object("Box", document.document().layers().current(), box(side),
                                          core::Millimetres{0.1});
    if (!add || !document.push(*std::move(add))) {
        qFatal("Cannot add a cube");
    }
}

// The window's title as Qt shows it: its `[*]` placeholder a `*` while the
// window is modified, and nothing while not.
QString shown_title(const MainWindow& window) {
    QString title = window.windowTitle();
    return title.replace(u"[*]"_s, window.isWindowModified() ? u"*"_s : QString());
}

// The status-bar chip named `name` in `window`.
QToolButton& chip(const MainWindow& window, const QString& name) {
    auto* button = window.findChild<QToolButton*>(name);
    if (button == nullptr) {
        qFatal("The window has no %s", qUtf8Printable(name));
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return *button;
}

// A US 7 comfort-fit shank, 3 by 1.8 mm, as `ring shank us 7 comfort 3 1.8`
// makes it.
geometry::Shape us7_shank() {
    const auto profile = core::profile_outline(core::ProfileKind::ComfortFit,
                                               core::Millimetres{3.0}, core::Millimetres{1.8});
    if (!profile) {
        qFatal("Cannot outline the profile");
        std::unreachable();
    }
    auto made = geometry::make_shank(
        core::RingSize::from_us(core::UsRingSize::from_number(7.0).value()), *profile, *profile);
    if (!made) {
        qFatal("Cannot make the shank");
        std::unreachable();
    }
    return *std::move(made);
}

// What Export for Printing writes to `path` with `options`, once its job
// has landed: nothing if it was refused, failed or was cancelled.
std::optional<PrintExport> printed_to(MainWindow& window, DocumentController& document,
                                      const QString& path, const geometry::PrintOptions& options) {
    std::optional<PrintExport> printed;
    if (!window.print_to(path, options,
                         [&printed](const PrintExport& written) { printed = written; })) {
        return std::nullopt;
    }
    if (!wait_for_job(document)) {
        qFatal("The print export never ended");
    }
    return printed;
}

// Runs File > Open of `path` to its end: whether its design is the open one.
bool opened_from(MainWindow& window, DocumentController& document, const QString& path) {
    if (!window.open_from(path)) {
        return false;
    }
    if (!wait_for_job(document)) {
        qFatal("The opening never ended");
    }
    return window.statusBar()->currentMessage() == u"Opened %1"_s.arg(QFileInfo(path).fileName());
}

// Runs File > Import of `path` to its end: whether its job started. Once it
// has, its landing has run, and the status bar says what it added or why
// it added nothing.
bool imported_from(MainWindow& window, DocumentController& document, const QString& path) {
    if (!window.import_from(path)) {
        return false;
    }
    if (!wait_for_job(document)) {
        qFatal("The import never ended");
    }
    return true;
}

// The Rhino fixture `name`, written by openNURBS when the tests run (the
// `rhino_corpus` CTest fixture; no .3dm is committed, ADR026).
QString rhino_fixture(const char* name) {
    return QString::fromUtf8(LILIVY_RHINO_CORPUS_DIR "/") + QString::fromUtf8(name);
}

// `count` balls 1 mm across in a row along X, 2 mm apart: separate
// solids, the shape a pavé's loose beads have before they are united.
void add_beads(DocumentController& document, int count) {
    constexpr double kPitch = 2.0;
    for (int index = 0; index < count; ++index) {
        auto ball = geometry::make_sphere(
            core::Point3{.x = kPitch * static_cast<double>(index), .y = 0.0, .z = 0.0},
            core::Millimetres{0.5});
        if (!ball) {
            qFatal("Cannot make a bead");
        }
        auto add = geometry::Edit::add_object("Bead", core::LayerTable::kDefaultLayer,
                                              *std::move(ball), core::Millimetres{0.1});
        if (!add || !document.push(*std::move(add))) {
            qFatal("Cannot add a bead");
        }
    }
}

class MainWindowTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // Every test starts from the default settings (all ui tests share one
    // file): a test that fails before it restores a switch it turned off
    // must not take the tests after it down too.
    void init() { QSettings{}.clear(); }

    // Every dock is in the shown window, open and visible, under its name,
    // and so is the panel it holds.
    void docks_exist() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        for (const QString& name :
             std::array{u"quick"_s, u"recent"_s, u"layers"_s, u"properties"_s, u"command"_s}) {
            const auto* dock = window.findChild<DockWidget*>(name);
            QVERIFY2(dock != nullptr, qPrintable(name));
            QVERIFY2(dock->isOpen(), qPrintable(name));
            QVERIFY2(dock->isVisible(), qPrintable(name));
            QVERIFY2(dock->widget() != nullptr, qPrintable(name));
            QVERIFY2(dock->widget()->isVisible(), qPrintable(name));
            QVERIFY2(!dock->widget()->isWindow(), qPrintable(name));
        }
    }

    // Closing the command dock hides it; its View action opens it again where
    // it was: inside the main window rather than floating, and under the views.
    void command_dock_closes_and_restores() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        const QPointer<DockWidget> dock = window.findChild<DockWidget*>(u"command"_s);
        QVERIFY(dock != nullptr);
        QAction* restore = menu_action(window, u"view"_s, u"show_command"_s);
        QVERIFY(restore != nullptr);
        const auto place_of = [&window](const QWidget& widget) {
            return QRect(widget.mapTo(&window, QPoint(0, 0)), widget.size());
        };
        const QRect before = place_of(*dock);
        QVERIFY(before.top() > place_of(window.viewports()).bottom());

        dock->forceClose();
        QVERIFY(!dock->isOpen());
        QVERIFY(!dock->isVisible());
        QVERIFY(!restore->isChecked());

        restore->trigger();
        QVERIFY(dock->isOpen());
        QVERIFY(dock->isVisible());
        QVERIFY(!dock->isFloating());
        QVERIFY(window.isAncestorOf(dock));
        QTRY_COMPARE(place_of(*dock), before);
        QVERIFY(before.top() > place_of(window.viewports()).bottom());
    }

    // A dock closed through its View action has no Qt parent left, so Qt
    // would not delete it: the window must. Under Valgrind and ASan a dock
    // the window failed to delete is also a leak.
    void window_deletes_a_closed_dock() {
        QPointer<DockWidget> dock;
        {
            DocumentController document;
            MainWindow window(document);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));

            dock = window.findChild<DockWidget*>(u"command"_s);
            QVERIFY(dock != nullptr);
            QAction* toggle = menu_action(window, u"view"_s, u"show_command"_s);
            QVERIFY(toggle != nullptr);

            toggle->trigger();
            QVERIFY(!dock->isOpen());
            QCOMPARE(dock->parent(), nullptr);
        }
        QVERIFY(dock.isNull());
    }

    // The viewport grid is the central widget, shown inside the window, and
    // the Layers and Command docks hold their panels: the Command dock the
    // object snaps' row over the command line.
    void grid_and_panel_are_shown() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        ViewportGrid& grid = window.viewports();
        QCOMPARE(grid.window(), &window);
        QVERIFY(grid.isVisible());
        const auto* layers = window.findChild<DockWidget*>(u"layers"_s);
        QVERIFY(layers != nullptr);
        QVERIFY(qobject_cast<LayersPanel*>(layers->widget()) != nullptr);
        const auto* command = window.findChild<DockWidget*>(u"command"_s);
        QVERIFY(command != nullptr);
        const QWidget* area = command->widget();
        QVERIFY(area != nullptr);
        QCOMPARE(area->objectName(), u"command_area"_s);
        const auto* osnap = area->findChild<OsnapBar*>();
        const auto* panel = area->findChild<CommandPanel*>();
        QVERIFY(osnap != nullptr && panel != nullptr);
        QVERIFY(osnap->isVisible() && panel->isVisible());
        QVERIFY(osnap->geometry().bottom() < panel->geometry().top());
    }

    // Undo and Redo are in the Edit menu, under the standard keys and both
    // redo keys, and enabled only when there is something to undo or redo.
    void edit_menu_undoes_and_redoes() {
        DocumentController document;
        MainWindow window(document);
        QAction* undo = menu_action(window, u"edit"_s, u"undo"_s);
        QAction* redo = menu_action(window, u"edit"_s, u"redo"_s);
        QVERIFY(undo != nullptr);
        QVERIFY(redo != nullptr);
        for (const QKeySequence& key : QKeySequence::keyBindings(QKeySequence::Undo)) {
            QVERIFY(undo->shortcuts().contains(key));
        }
        QVERIFY(redo->shortcuts().contains(QKeySequence(Qt::CTRL | Qt::Key_Y)));
        QVERIFY(redo->shortcuts().contains(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)));
        QVERIFY(!undo->isEnabled());
        QVERIFY(!redo->isEnabled());

        const core::Rgb red{.red = 255, .green = 0, .blue = 0};
        QVERIFY(document.push(geometry::Edit::add_layer("Stones", red)));
        QVERIFY(undo->isEnabled());
        QVERIFY(!redo->isEnabled());

        undo->trigger();
        QCOMPARE(document.document().layers().layers().size(), 1U);
        QVERIFY(!undo->isEnabled());
        QVERIFY(redo->isEnabled());

        redo->trigger();
        QCOMPARE(document.document().layers().layers().size(), 2U);
        QVERIFY(undo->isEnabled());
        QVERIFY(!redo->isEnabled());
    }

    // Every view reads an object's geometry once, when it is added: edits of
    // its layer's name or colour, and of which layer is current, read
    // nothing again. Undoing the addition lets the object go.
    void scene_reads_only_what_changed() {
        DocumentController document;
        MainWindow window(document);
        const auto views = [&window] {
            return std::array{&window.viewports().viewport(core::StandardView::Top),
                              &window.viewports().viewport(core::StandardView::Front),
                              &window.viewports().viewport(core::StandardView::Right),
                              &window.viewports().viewport(core::StandardView::Perspective)};
        };
        const auto expect = [&views](std::uint64_t reads, std::size_t items) {
            for (const Viewport* view : views()) {
                QCOMPARE(view->reads(), reads);
                QCOMPARE(view->item_count(), items);
            }
        };
        expect(0, 0);

        auto box = geometry::make_box(core::Millimetres{2.0}, core::Millimetres{3.0},
                                      core::Millimetres{4.0});
        QVERIFY(box.has_value());
        auto add = geometry::Edit::add_object("Box", core::LayerTable::kDefaultLayer, *box,
                                              core::Millimetres{0.1});
        QVERIFY(add.has_value());
        QVERIFY(document.push(*std::move(add)));
        expect(1, 1);

        const core::LayerId metal = core::LayerTable::kDefaultLayer;
        QVERIFY(document.push(geometry::Edit::rename_layer(metal, "Metal")));
        expect(1, 1);
        const core::Rgb red{.red = 255, .green = 0, .blue = 0};
        QVERIFY(document.push(geometry::Edit::set_layer_colour(metal, red)));
        expect(1, 1);
        QVERIFY(document.push(geometry::Edit::add_layer("Stones", red)));
        const core::LayerId stones = document.document().layers().layers().back().id;
        QVERIFY(document.push(geometry::Edit::set_current_layer(stones)));
        expect(1, 1);

        // Back to the addition, and before it.
        for (int edit = 0; edit < 4; ++edit) {
            document.undo();
        }
        expect(1, 1);
        document.undo();
        expect(1, 0);
    }

    // A new shape for an object is new geometry under the same id: every
    // view reads it again, and again at its undo and its redo, each of which
    // changes the object's revision.
    void scene_reads_a_replaced_shape() {
        DocumentController document;
        MainWindow window(document);
        const auto expect = [&window](std::uint64_t reads) {
            for (const auto view : {core::StandardView::Top, core::StandardView::Front,
                                    core::StandardView::Right, core::StandardView::Perspective}) {
                QCOMPARE(window.viewports().viewport(view).reads(), reads);
                QCOMPARE(window.viewports().viewport(view).item_count(), 1U);
            }
        };
        auto add = geometry::Edit::add_object("Box", core::LayerTable::kDefaultLayer, box(2.0),
                                              core::Millimetres{0.1});
        QVERIFY(add.has_value());
        QVERIFY(document.push(*std::move(add)));
        expect(1);

        const geometry::ObjectId id = document.document().model().objects().front().id;
        auto replace = geometry::Edit::replace_shape(id, box(3.0), core::Millimetres{0.1});
        QVERIFY(replace.has_value());
        QVERIFY(document.push(*std::move(replace)));
        expect(2);
        document.undo();
        expect(3);
        document.redo();
        expect(4);
    }

    // File > Import reads a STEP file into the document, as a job, in one undo
    // step: its objects, on the layers it names, the one the document lacks
    // added in its object's colour. One undo takes the objects and the layer
    // away.
    void import_adds_objects_and_layers_in_one_step() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(u"ring.step"_s);
        const core::Rgb gold{.red = 212, .green = 175, .blue = 55};
        const std::array written{
            geometry::ExportObject{
                .name = "Shank", .layer = "Metal", .colour = gold, .shape = box(2.0)},
            geometry::ExportObject{
                .name = "Seat", .layer = "Default", .colour = gold, .shape = box(1.0)}};
        QVERIFY(geometry::export_step(std::filesystem::path{path.toStdU16String()}, written));

        DocumentController document;
        MainWindow window(document);
        QVERIFY(menu_action(window, u"file"_s, u"import"_s) != nullptr);
        QVERIFY(menu_action(window, u"file"_s, u"export_selected"_s) != nullptr);
        QVERIFY(menu_action(window, u"file"_s, u"export_all"_s) != nullptr);
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        panel->run(u"box"_s);  // Waits for its arguments.
        QVERIFY(panel->waiting());
        // A job (ADR024): a second import and an export are refused while
        // it runs, before anything else is checked. The command that
        // waited could make no edit meanwhile: it has ended.
        QVERIFY(window.import_from(path));
        QVERIFY(!panel->waiting());
        QVERIFY(document.busy());
        QCOMPARE(window.statusBar()->currentMessage(), u"Importing ring.step… (Esc cancels)"_s);
        QVERIFY(!window.import_from(path));
        QCOMPARE(window.statusBar()->currentMessage(), busy_refusal(u"Import"_s));
        QVERIFY(!window.export_to(directory.filePath(u"all.stl"_s), false));
        QCOMPARE(window.statusBar()->currentMessage(), busy_refusal(u"Import"_s));
        QVERIFY(wait_for_job(document));
        QCOMPARE(window.statusBar()->currentMessage(), u"Imported 2 objects from ring.step"_s);

        const geometry::Document& current = document.document();
        QCOMPARE(current.layers().layers().size(), 2U);
        const auto metal = current.layers().id_of("Metal");
        QVERIFY(metal.has_value());
        QCOMPARE(current.layers().layer(*metal)->get().colour, gold);
        const auto objects = current.model().objects();
        QCOMPARE(objects.size(), 2U);
        QCOMPARE(objects[0].name, std::string{"Shank"});
        QCOMPARE(objects[0].layer, *metal);
        QCOMPARE(objects[1].name, std::string{"Seat"});
        QCOMPARE(objects[1].layer, core::LayerTable::kDefaultLayer);

        menu_action(window, u"edit"_s, u"undo"_s)->trigger();
        QVERIFY(current.model().objects().empty());
        QCOMPARE(current.layers().layers().size(), 1U);
        QVERIFY(!current.can_undo());
    }

    // An import the file refuses changes nothing, and says why, naming it:
    // a kind of file Import does not read at once, a file it cannot read
    // when its job lands.
    void refused_import_is_reported() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        QVERIFY(imported_from(window, document, directory.filePath(u"missing.stl"_s)));
        QVERIFY(window.statusBar()->currentMessage().startsWith(u"missing.stl: "_s));
        QVERIFY(!window.import_from(directory.filePath(u"ring.obj"_s)));
        QVERIFY(!document.busy());
        QCOMPARE(window.statusBar()->currentMessage(),
                 u"ring.obj: choose a .step, .stp, .stl or .3dm file"_s);
        QVERIFY(document.document().model().objects().empty());
        QVERIFY(!document.document().can_undo());
    }

    // An STL file is one object named for the file: a name made to read as
    // another comes in cleaned, as those inside a file do, or no Save would
    // take the design (#157). No line about such a file holds the character
    // either, nor does the title.
    void a_file_name_that_deceives_is_cleaned() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        add_cube(document, 2.0);
        const QString deceives = u"ring\u202Egpj"_s;
        const QString stl = directory.filePath(deceives + u".stl"_s);
        QVERIFY(printed_to(window, document, stl, geometry::PrintOptions{}).has_value());
        QCOMPARE(window.statusBar()->currentMessage(), u"Exported for printing to ringgpj.stl"_s);
        QVERIFY(QFileInfo::exists(stl));
        QVERIFY(window.export_to(stl, false));
        QCOMPARE(window.statusBar()->currentMessage(), u"Exported to ringgpj.stl"_s);
        QVERIFY(imported_from(window, document, stl));
        QCOMPARE(window.statusBar()->currentMessage(), u"Imported 1 object from ringgpj.stl"_s);
        QCOMPARE(document.document().model().objects().back().name, std::string{"ringgpj"});

        const QString design = directory.filePath(deceives + u".lilivy"_s);
        QVERIFY(window.save_to(design));
        QCOMPARE(window.statusBar()->currentMessage(), u"Saved to ringgpj.lilivy"_s);
        QCOMPARE(shown_title(window), u"ringgpj.lilivy — Lilivy"_s);
        QCOMPARE(window.render_studio().design(), u"ringgpj"_s);  // Its pictures' name.
        QVERIFY(QFileInfo::exists(design));
    }

    // A triangle of an STL file wound against the rest is turned, and told of (#146).
    void import_tells_of_turned_triangles() {
        const QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        const std::array<const char*, 4> corners{"0 0 0", "5 0 0", "0 5 0", "0 0 5"};
        // A tetrahedron, its last `against` faces the other way round.
        constexpr std::array<std::array<std::size_t, 3>, 4> kFaces{
            {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {0, 3, 2}}};
        const auto write = [&](const QString& name, std::size_t against) {
            QByteArray text{"solid t\n"};
            for (std::size_t face = 0; face < kFaces.size(); ++face) {
                auto [a, b, c] = kFaces.at(face);
                if (face + against >= kFaces.size()) {
                    std::swap(b, c);
                }
                text += "facet normal 0 0 0\nouter loop\n";
                for (const std::size_t corner : {a, b, c}) {
                    text += QByteArray{"vertex "} + corners.at(corner) + "\n";
                }
                text += "endloop\nendfacet\n";
            }
            text += "endsolid t\n";
            QFile file{directory.filePath(name)};
            return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
        };
        QVERIFY(write(u"one.stl"_s, 1));
        QVERIFY(imported_from(window, document, directory.filePath(u"one.stl"_s)));
        QCOMPARE(
            window.statusBar()->currentMessage(),
            u"Imported 1 object from one.stl (1 triangle turned to face as those round it do)"_s);
        QVERIFY(write(u"two.stl"_s, 2));
        QVERIFY(imported_from(window, document, directory.filePath(u"two.stl"_s)));
        QCOMPARE(
            window.statusBar()->currentMessage(),
            u"Imported 1 object from two.stl (2 triangles turned to face as those round them do)"_s);
    }

    // The status bar quotes an import's first three notes and counts the
    // rest, which the Command log lists.
    void import_summary_quotes_three_notes() {
        QCOMPARE(import_summary(1, {}, u"ring.stl"_s), u"Imported 1 object from ring.stl"_s);
        QCOMPARE(import_summary(2, {u"a"_s, u"b"_s}, u"ring.step"_s),
                 u"Imported 2 objects from ring.step (a; b)"_s);
        QCOMPARE(import_summary(1, {u"a"_s, u"b"_s, u"c"_s, u"d"_s, u"e"_s}, u"ring.3dm"_s),
                 u"Imported 1 object from ring.3dm (a; b; c; and 2 more in the Command log)"_s);
    }

    // File > Import reads a Rhino file: one object on the layer the file
    // names by its full path, added in its colour, as one undo step. What a
    // file holds that is never imported is said, and the rest imported.
    void rhino_import_adds_its_layer_in_its_colour() {
        DocumentController document;
        MainWindow window(document);
        add_cube(document, 1.0);
        QVERIFY(imported_from(window, document, rhino_fixture("layered.3dm")));
        QCOMPARE(window.statusBar()->currentMessage(), u"Imported 1 object from layered.3dm"_s);

        const geometry::Document& current = document.document();
        QCOMPARE(current.layers().layers().size(), 2U);
        const auto shank = current.layers().id_of("Metal::Shank");
        QVERIFY(shank.has_value());
        const core::Rgb red{.red = 255, .green = 0, .blue = 0};
        QCOMPARE(current.layers().layer(*shank)->get().colour, red);
        const auto objects = current.model().objects();
        QCOMPARE(objects.size(), 2U);
        QCOMPARE(objects[1].layer, *shank);
        QVERIFY(geometry::is_solids(objects[1].shape));

        menu_action(window, u"edit"_s, u"undo"_s)->trigger();
        QCOMPARE(current.model().objects().size(), 1U);
        QCOMPARE(current.layers().layers().size(), 1U);

        QVERIFY(imported_from(window, document, rhino_fixture("leftovers.3dm")));
        const QString said = window.statusBar()->currentMessage();
        QVERIFY2(said.startsWith(u"Imported 1 object from leftovers.3dm (left out: "_s),
                 qPrintable(said));
        QVERIFY2(said.count(u"left out: "_s) == 2, qPrintable(said));  // A point, a linked block.
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        QVERIFY2(last_logged(*panel).startsWith(u"leftovers.3dm: left out: block "_s),
                 qPrintable(last_logged(*panel)));  // Every note, in the Command log.
        QCOMPARE(current.model().objects().size(), 2U);
    }

    // Export All to a .3dm file is a job, which ends a waiting command and
    // refuses another export while it runs; imported into a new design,
    // the file gives back the same objects, on the same layers, in their
    // colours.
    void rhino_export_round_trips_through_import() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(u"design.3dm"_s);
        const core::Rgb gold{.red = 212, .green = 175, .blue = 55};
        DocumentController document;
        // Closed before the design is read back: no two windows at once.
        auto writer = std::make_unique<MainWindow>(document);
        MainWindow& window = *writer;
        QVERIFY(menu_action(window, u"file"_s, u"export_all"_s) != nullptr);
        QVERIFY(document.push(geometry::Edit::add_layer("Metal::Shank", gold)));
        const auto metal = document.document().layers().id_of("Metal::Shank");
        QVERIFY(metal.has_value());
        auto shank =
            geometry::Edit::add_object("Shank", *metal, us7_shank(), core::Millimetres{0.1});
        QVERIFY(shank.has_value());
        QVERIFY(document.push(*std::move(shank)));
        add_cube(document, 2.0);

        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        panel->run(u"box"_s);  // Waits for its arguments.
        QVERIFY(window.export_to(path, false));
        QVERIFY(!panel->waiting());
        QVERIFY(document.busy());
        QCOMPARE(window.statusBar()->currentMessage(), u"Exporting to design.3dm… (Esc cancels)"_s);
        QVERIFY(!window.export_to(directory.filePath(u"again.3dm"_s), false));
        QCOMPARE(window.statusBar()->currentMessage(), busy_refusal(u"Export"_s));
        QVERIFY(wait_for_job(document));
        QCOMPARE(window.statusBar()->currentMessage(), u"Exported to design.3dm"_s);
        // Only the file: the folder it was written in went with the landing.
        QCOMPARE(QDir{directory.path()}.entryList(QDir::AllEntries | QDir::NoDotAndDotDot |
                                                  QDir::Hidden),
                 QStringList{u"design.3dm"_s});

        writer.reset();
        DocumentController other;
        MainWindow reader(other);
        QVERIFY(imported_from(reader, other, path));
        QCOMPARE(reader.statusBar()->currentMessage(), u"Imported 2 objects from design.3dm"_s);
        const auto before = document.document().model().objects();
        const auto after = other.document().model().objects();
        QCOMPARE(after.size(), before.size());
        for (std::size_t index = 0; index < before.size(); ++index) {
            QCOMPARE(after[index].name, before[index].name);
            const auto& was = document.document().layers().layer(before[index].layer)->get();
            const auto& is = other.document().layers().layer(after[index].layer)->get();
            QCOMPARE(is.name, was.name);
            QCOMPARE(is.colour, was.colour);
            QVERIFY(geometry::is_solids(after[index].shape));
            const auto expected = geometry::volume(before[index].shape);
            const auto landed = geometry::volume(after[index].shape);
            QVERIFY(expected.has_value() && landed.has_value());
            QVERIFY2(std::abs(*landed - *expected) <= *expected * 1e-4,
                     qPrintable(u"%1 against %2"_s.arg(*landed).arg(*expected)));
        }
    }

    // A layer Rhino takes for another is written under a number, which the
    // status bar and the Command log say (#163).
    void a_rhino_export_tells_of_the_layers_it_renames() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        for (const char* const name : {"Gold", "gold"}) {
            QVERIFY(document.push(
                geometry::Edit::add_layer(name, core::Rgb{.red = 212, .green = 175, .blue = 55})));
            QVERIFY(document.push(geometry::Edit::set_current_layer(
                document.document().layers().layers().back().id)));
            add_cube(document, 2.0);
        }
        QVERIFY(window.export_to(directory.filePath(u"design.3dm"_s), false));
        QVERIFY(wait_for_job(document));
        const QString note =
            u"layer \"gold\" is written as \"gold 02\": Rhino does not tell "
            "capitals from small letters in layer names"_s;
        QCOMPARE(window.statusBar()->currentMessage(), u"Exported to design.3dm (%1)"_s.arg(note));
        const auto* const panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        QCOMPARE(last_logged(*panel), u"design.3dm: %1"_s.arg(note));
    }

    // The exports that run as jobs move their file into place at the end: a
    // link they are given stays one, as with every other export.
    void a_job_export_keeps_a_link() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        add_cube(document, 2.0);
        for (const QString& name : {u"design.3dm"_s, u"print.stl"_s}) {
            const QString there = directory.filePath(u"real-"_s + name);
            const QString link = directory.filePath(name);
            {
                QFile file{there};
                QVERIFY(file.open(QIODevice::WriteOnly));
                QCOMPARE(file.write("old"), 3);
            }
            std::error_code error;
            std::filesystem::create_symlink(to_path(there), to_path(link), error);
            if (error) {
                QSKIP("no symbolic link can be made here");
            }
            if (name.endsWith(u".stl"_s)) {
                QVERIFY(printed_to(window, document, link, geometry::PrintOptions{}).has_value());
            } else {
                QVERIFY(window.export_to(link, false));
                QVERIFY(wait_for_job(document));
            }
            QVERIFY(std::filesystem::is_symlink(to_path(link)));
            QVERIFY(QFileInfo(there).size() > 3);
        }
    }

    // A cancelled .3dm export leaves the file that was there, and the
    // runner says so.
    void a_cancelled_rhino_export_leaves_the_file_there() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(u"design.3dm"_s);
        {
            QFile kept(path);
            QVERIFY(kept.open(QIODevice::WriteOnly));
            kept.write("kept");
        }
        DocumentController document;
        MainWindow window(document);
        add_cube(document, 2.0);
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        QVERIFY(window.export_to(path, false));
        document.jobs().cancel();
        QVERIFY(wait_for_job(document));
        QCOMPARE(last_logged(*panel), u"Cancelled"_s);
        QFile kept(path);
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), QByteArray{"kept"});
        QCOMPARE(QDir{directory.path()}.entryList(QDir::AllEntries | QDir::NoDotAndDotDot |
                                                  QDir::Hidden),
                 QStringList{u"design.3dm"_s});
    }

    // An import that would leave the design more layers than a design file
    // saves is refused whole, rather than every Save after it; one that adds
    // no layer still imports. The objects' cap is checked at its bound
    // through `unsaveable` only: the landing's call of it would need a
    // document of 100,000 objects.
    void import_past_the_layer_cap_is_refused() {
        core::LayerTable layers;
        for (std::size_t index = layers.layers().size(); index < geometry::kNativeLayerCap;
             ++index) {
            QVERIFY(layers.add("Layer " + std::to_string(index), core::LayerTable::kDefaultColour)
                        .has_value());
        }
        const auto refused =
            import_file(layers, rhino_fixture("layered.3dm"), geometry::Interrupt::never());
        QVERIFY(!refused.has_value());
        QCOMPARE(refused.error(),
                 u"The design would hold 1001 layers, more than the 1000 a design file can save"_s);
        const auto taken =
            import_file(layers, rhino_fixture("box.3dm"), geometry::Interrupt::never());
        QVERIFY(taken.has_value());
        QCOMPARE(taken->objects, 1U);

        QVERIFY(!unsaveable(geometry::kNativeObjectCap, geometry::kNativeLayerCap).has_value());
        const auto over = unsaveable(geometry::kNativeObjectCap + 1, 1);
        QVERIFY(over.has_value());
        QCOMPARE(*over,
                 u"The design would hold 100001 objects, more than the 100000 a design file can "
                 u"save"_s);
    }

    // A cancelled import adds nothing, and the runner says so: a cancel
    // always wins over a landing not yet run.
    void a_cancelled_import_adds_nothing() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(u"ring.step"_s);
        const std::array written{geometry::ExportObject{
            .name = "Shank", .layer = "Metal", .colour = {}, .shape = box(2.0)}};
        QVERIFY(geometry::export_step(to_path(path), written));

        DocumentController document;
        MainWindow window(document);
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        QVERIFY(window.import_from(path));
        document.jobs().cancel();
        QVERIFY(wait_for_job(document));
        QCOMPARE(last_logged(*panel), u"Cancelled"_s);
        QVERIFY(document.document().model().objects().empty());
        QCOMPARE(document.document().layers().layers().size(), 1U);
        QVERIFY(!document.document().can_undo());
    }

    // An import onto a locked layer is refused whole, naming the layer: the
    // one a STEP file names, once it is read, or the current one an STL
    // file goes to, at once. Unlocked, the STL file imports through the job
    // as the geometry layer reads it, one solid named for the file.
    void import_onto_a_locked_layer_names_it() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString step = directory.filePath(u"ring.step"_s);
        const QString stl = directory.filePath(u"ring.stl"_s);
        const std::array written{geometry::ExportObject{
            .name = "Seat", .layer = "Default", .colour = {}, .shape = box(1.0)}};
        QVERIFY(geometry::export_step(std::filesystem::path{step.toStdU16String()}, written));
        const std::array shapes{box(1.0)};
        QVERIFY(geometry::export_stl(std::filesystem::path{stl.toStdU16String()}, shapes,
                                     kDisplayDeflection, true));

        DocumentController document;
        MainWindow window(document);
        QVERIFY(
            document.push(geometry::Edit::set_layer_locked(core::LayerTable::kDefaultLayer, true)));
        const QString refusal = u"Layer Default is locked: unlock it to import onto it"_s;
        QVERIFY(imported_from(window, document, step));
        QCOMPARE(window.statusBar()->currentMessage(), refusal);
        QVERIFY(!window.import_from(stl));
        QVERIFY(!document.busy());
        QCOMPARE(window.statusBar()->currentMessage(), refusal);
        QVERIFY(document.document().model().objects().empty());

        QVERIFY(document.push(
            geometry::Edit::set_layer_locked(core::LayerTable::kDefaultLayer, false)));
        QVERIFY(imported_from(window, document, stl));
        QCOMPARE(window.statusBar()->currentMessage(), u"Imported 1 object from ring.stl"_s);
        const auto objects = document.document().model().objects();
        QCOMPARE(objects.size(), 1U);
        QCOMPARE(objects[0].name, std::string{"ring"});
        QCOMPARE(objects[0].layer, core::LayerTable::kDefaultLayer);
        QVERIFY(geometry::is_solids(objects[0].shape));
        const auto read = geometry::import_stl(to_path(stl));
        QVERIFY(read.has_value());
        const auto expected = geometry::volume(*read);
        const auto landed = geometry::volume(objects[0].shape);
        QVERIFY(expected.has_value() && landed.has_value());
        QCOMPARE(*landed, *expected);
    }

    // Export All writes every object; Export Selected only the selected ones,
    // and nothing when nothing is.
    void export_writes_all_or_the_selection() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        const QString all = directory.filePath(u"all.stl"_s);
        QVERIFY(!window.export_to(all, false));
        QCOMPARE(window.statusBar()->currentMessage(), u"The document is empty"_s);

        for (const double side : {1.0, 2.0}) {
            auto add = geometry::Edit::add_object("Box", core::LayerTable::kDefaultLayer, box(side),
                                                  core::Millimetres{0.1});
            QVERIFY(add.has_value());
            QVERIFY(document.push(*std::move(add)));
        }
        QVERIFY(window.export_to(all, false));
        QCOMPARE(window.statusBar()->currentMessage(), u"Exported to all.stl"_s);
        // A binary STL: a header, a count, and 50 bytes for each of the two
        // boxes' twelve triangles.
        QCOMPARE(QFileInfo(all).size(), 84 + (50 * 24));

        const QString selected = directory.filePath(u"selected.step"_s);
        QVERIFY(!window.export_to(selected, true));
        QCOMPARE(window.statusBar()->currentMessage(), u"Nothing is selected"_s);
        document.select(document.document().model().objects().back().id, SelectMode::Replace);
        QVERIFY(window.export_to(selected, true));
        const auto read = geometry::import_step(std::filesystem::path{selected.toStdU16String()});
        QVERIFY(read.has_value());
        QCOMPARE(read->size(), 1U);
        QCOMPARE(read->front().layer, std::string{"Default"});
    }

    // Export for Printing writes a metal shank and reports what it weighs
    // cast, the weight Properties gives; a shrinkage allowance scales the
    // file, not the weight. A curve, a file not STL and an empty document
    // are refused, naming why.
    void print_reports_the_weight_of_an_18k_shank() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        QVERIFY(menu_action(window, u"file"_s, u"export_for_printing"_s) != nullptr);
        const QString path = directory.filePath(u"ring.stl"_s);
        QVERIFY(!window.print_to(path, geometry::PrintOptions{}));
        QCOMPARE(window.statusBar()->currentMessage(), u"The document is empty"_s);

        const geometry::Shape shank = us7_shank();
        auto add = geometry::Edit::add_object("Shank", core::LayerTable::kDefaultLayer, shank,
                                              core::Millimetres{0.1},
                                              core::Metal{.alloy = core::Alloy::Gold18kYellow});
        QVERIFY(add.has_value());
        QVERIFY(document.push(*std::move(add)));
        const QString weight = weight_of(shank, core::Alloy::Gold18kYellow);

        const auto printed = printed_to(window, document, path, geometry::PrintOptions{});
        QVERIFY(printed.has_value());
        QCOMPARE(window.statusBar()->currentMessage(), u"Exported for printing to ring.stl"_s);
        QCOMPARE(printed->metal_objects, 1U);
        const QString summary = print_summary(*printed);
        QVERIFY2(summary.startsWith(u"1 solid, "_s), qPrintable(summary));
        QVERIFY2(summary.contains(u"Metal: %1 g cast"_s.arg(weight)), qPrintable(summary));
        QVERIFY2(!summary.contains(u"shrinkage"_s), qPrintable(summary));
        document.set_selection(std::array{document.document().model().objects().front().id});
        QCOMPARE(properties_text(window, u"properties_weight"_s), u"%1 g"_s.arg(weight));

        geometry::PrintOptions shrunk;
        shrunk.shrinkage = 0.02;
        const auto scaled = printed_to(window, document, path, shrunk);
        QVERIFY(scaled.has_value());
        const QString scaled_summary = print_summary(*scaled);
        QVERIFY2(scaled_summary.contains(u"for 2 % shrinkage"_s), qPrintable(scaled_summary));
        QVERIFY2(scaled_summary.contains(u"Metal: %1 g cast"_s.arg(weight)),
                 qPrintable(scaled_summary));

        auto rail = geometry::make_ring_rail(
            core::RingSize::from_us(core::UsRingSize::from_number(7.0).value()));
        QVERIFY(rail.has_value());
        auto add_rail = geometry::Edit::add_object("Rail", core::LayerTable::kDefaultLayer, *rail,
                                                   core::Millimetres{0.1});
        QVERIFY(add_rail.has_value());
        QVERIFY(document.push(*std::move(add_rail)));
        // Chosen, a curve is refused by name; with nothing selected, the
        // whole design prints and the curve is left out.
        document.select_all();
        QVERIFY(!window.print_to(path, geometry::PrintOptions{}));
        QCOMPARE(window.statusBar()->currentMessage(),
                 u"'Rail' is not a solid: only closed solids can be printed"_s);
        document.select_none();
        const auto whole = printed_to(window, document, path, geometry::PrintOptions{});
        QVERIFY(whole.has_value());
        QCOMPARE(whole->others_left_out, 1U);
        QVERIFY2(print_summary(*whole).endsWith(u"1 object that is not a solid left out"_s),
                 qPrintable(print_summary(*whole)));
        QVERIFY(!window.print_to(directory.filePath(u"ring.step"_s), geometry::PrintOptions{}));
        QCOMPARE(window.statusBar()->currentMessage(), u"ring.step: choose a .stl file to print"_s);
    }

    // Export for Printing is a job (#116): the window stays free while it
    // runs, another job is refused meanwhile, and ten separate beads, the
    // worst case of its overlap check, print as ten solids.
    void print_runs_as_a_job() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        add_beads(document, 10);
        const QString path = directory.filePath(u"beads.stl"_s);

        std::optional<PrintExport> printed;
        QVERIFY(window.print_to(path, geometry::PrintOptions{},
                                [&printed](const PrintExport& written) { printed = written; }));
        QVERIFY(document.busy());
        QCOMPARE(window.statusBar()->currentMessage(),
                 u"Exporting for printing to beads.stl… (Esc cancels)"_s);
        QVERIFY(!window.print_to(path, geometry::PrintOptions{}));  // One job at a time.
        QVERIFY(wait_for_job(document));
        QVERIFY2(printed.has_value(), qPrintable(window.statusBar()->currentMessage()));
        QCOMPARE(window.statusBar()->currentMessage(), u"Exported for printing to beads.stl"_s);
        QCOMPARE(printed->report.solids, 10U);
        QVERIFY(QFileInfo::exists(path));
    }

    // Export for Printing's dialog offers "Unite overlapping parts", off:
    // left off, two overlapping balls are refused; ticked, they print as
    // one solid, and the report says two parts were united. Qt's own file
    // dialog stands in for the system's, which a test cannot answer.
    void print_dialog_unites_overlapping_parts() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        for (const double x : {0.0, 1.0}) {
            auto ball = geometry::make_sphere(core::Point3{.x = x, .y = 0.0, .z = 0.0},
                                              core::Millimetres{1.0});
            QVERIFY(ball.has_value());
            auto add = geometry::Edit::add_object("Ball", core::LayerTable::kDefaultLayer,
                                                  *std::move(ball), core::Millimetres{0.1});
            QVERIFY(add.has_value());
            QVERIFY(document.push(*std::move(add)));
        }
        QAction* action = menu_action(window, u"file"_s, u"export_for_printing"_s);
        QVERIFY(action != nullptr);
        const QString path = directory.filePath(u"balls.stl"_s);
        const bool native = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
        const auto restore = qScopeGuard(
            [native] { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });

        for (const bool unite : {false, true}) {
            // Ticks the box or leaves it, then names the file, as each
            // dialog comes up: both are modal, and each `exec` runs the
            // event loop that runs the timer.
            bool offered_off = false;
            bool named = false;
            QTimer answer;
            answer.setInterval(0);
            QObject::connect(&answer, &QTimer::timeout, &answer, [&] {
                QWidget* modal = QApplication::activeModalWidget();
                if (auto* files = qobject_cast<QFileDialog*>(modal); files != nullptr) {
                    files->selectFile(path);
                    QDialog& dialog = *files;  // Its `accept` is protected, QDialog's not.
                    dialog.accept();
                    named = true;
                    answer.stop();
                } else if (auto* options = qobject_cast<QDialog*>(modal);
                           options != nullptr && options->objectName() == u"print_options"_s) {
                    auto* box = options->findChild<QCheckBox*>(u"print_unite"_s);
                    if (box == nullptr) {
                        options->reject();
                        answer.stop();
                        return;
                    }
                    offered_off = !box->isChecked();
                    box->setChecked(unite);
                    options->accept();
                }
            });
            answer.start();
            action->trigger();
            answer.stop();
            QVERIFY(offered_off);
            QVERIFY(named);
            QVERIFY(wait_for_job(document));
            auto* shown = window.findChild<QMessageBox*>(u"print_report"_s);
            if (!unite) {
                QVERIFY(shown == nullptr);
                QVERIFY2(window.statusBar()->currentMessage().contains(u"overlap"_s),
                         qPrintable(window.statusBar()->currentMessage()));
                QVERIFY(!QFileInfo::exists(path));
                continue;
            }
            QVERIFY2(shown != nullptr, qPrintable(window.statusBar()->currentMessage()));
            const QString summary = shown->text();
            QVERIFY2(summary.startsWith(u"1 solid, "_s), qPrintable(summary));
            QVERIFY2(summary.contains(u"2 overlapping parts united"_s), qPrintable(summary));
            QVERIFY(QFileInfo::exists(path));
            shown->close();
        }
    }

    // Two 18k balls that overlap, united for printing, weigh what their
    // union does, from the file's volume less the shrinkage allowance, not
    // the two balls whole. The second ball plain, it is cast with the
    // first and weighed with it; of another alloy, the weight is of the parts
    // one by one, and the message says it is only about what the piece weighs.
    void united_print_weighs_the_union() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        const core::Metal gold{.alloy = core::Alloy::Gold18kYellow};
        for (const double x : {0.0, 1.0}) {
            auto ball = geometry::make_sphere(core::Point3{.x = x, .y = 0.0, .z = 0.0},
                                              core::Millimetres{1.0});
            QVERIFY(ball.has_value());
            auto add = geometry::Edit::add_object("Ball", core::LayerTable::kDefaultLayer,
                                                  *std::move(ball), core::Millimetres{0.1}, gold);
            QVERIFY(add.has_value());
            QVERIFY(document.push(*std::move(add)));
        }
        const QString path = directory.filePath(u"balls.stl"_s);
        geometry::PrintOptions options;
        options.unite_overlaps = true;
        options.shrinkage = 0.02;
        const auto print = [&document, &path, &options]() -> std::optional<PrintExport> {
            std::vector<geometry::ObjectId> ids;
            std::vector<geometry::Shape> shapes;
            for (const geometry::Object& object : document.document().model().objects()) {
                ids.push_back(object.id);
                shapes.push_back(object.shape);
            }
            const auto order = print_order(document.document(), ids, PrintScope::Chosen, path);
            if (!order) {
                return std::nullopt;
            }
            auto printed =
                print_shapes(shapes, *order, path, options, geometry::Interrupt::never());
            if (!printed) {
                return std::nullopt;
            }
            return *std::move(printed);
        };

        const auto united = print();
        QVERIFY(united.has_value());
        QCOMPARE(united->report.united, 2U);
        QVERIFY(!united->metal_approximate);
        const double scale = united->report.scale;
        const double grams = core::casting_weight(united->report.volume / (scale * scale * scale),
                                                  core::Alloy::Gold18kYellow)
                                 .value();
        QCOMPARE(united->metal_grams, grams);
        const double whole =
            2.0 *
            core::casting_weight(4.0 * std::numbers::pi / 3.0, core::Alloy::Gold18kYellow).value();
        // The lens the balls share is about a sixth of the two.
        QVERIFY2(united->metal_grams < whole * 0.9, qPrintable(print_summary(*united)));
        QVERIFY2(print_summary(*united).contains(u"Metal: "_s) &&
                     !print_summary(*united).contains(u"about"_s),
                 qPrintable(print_summary(*united)));

        const geometry::ObjectId second = document.document().model().objects().back().id;
        QVERIFY(document.push(geometry::Edit::set_metal(second, std::nullopt)));
        // A plain part is cast with the metal it is united into (#165).
        const auto plain = print();
        QVERIFY(plain.has_value());
        QVERIFY(!plain->metal_approximate);
        QCOMPARE(plain->metal_objects, 1U);
        QCOMPARE(plain->metal_grams, grams);

        // Which alloy the lens is of nobody can say.
        QVERIFY(document.push(geometry::Edit::set_metal(second, core::Alloy::Sterling925)));
        const auto mixed = print();
        QVERIFY(mixed.has_value());
        QVERIFY(mixed->metal_approximate);
        QCOMPARE(mixed->metal_objects, 2U);
        QVERIFY2(print_summary(*mixed).contains(u"Metal: about "_s),
                 qPrintable(print_summary(*mixed)));

        // Two plain parts united beside a metal one that overlaps nothing leave
        // its weight as it was.
        const geometry::ObjectId first = document.document().model().objects().front().id;
        QVERIFY(document.push(geometry::Edit::set_metal(first, std::nullopt)));
        QVERIFY(document.push(geometry::Edit::set_metal(second, std::nullopt)));
        auto far = geometry::make_sphere(core::Point3{.x = 9.0, .y = 0.0, .z = 0.0},
                                         core::Millimetres{1.0});
        QVERIFY(far.has_value());
        auto add = geometry::Edit::add_object("Far", core::LayerTable::kDefaultLayer,
                                              *std::move(far), core::Millimetres{0.1}, gold);
        QVERIFY(add.has_value());
        QVERIFY(document.push(*std::move(add)));
        const auto beside = print();
        QVERIFY(beside.has_value());
        QCOMPARE(beside->report.united, 2U);
        QVERIFY(!beside->metal_approximate);
        QVERIFY(std::abs(beside->metal_grams - (whole / 2.0)) < 1e-6);
    }

    // A cancelled print lands nothing and the runner says so; a print
    // stopped before it writes leaves no file.
    void a_cancelled_print_writes_nothing() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        add_beads(document, 10);
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);

        bool landed = false;
        QVERIFY(window.print_to(directory.filePath(u"beads.stl"_s), geometry::PrintOptions{},
                                [&landed](const PrintExport& /*written*/) { landed = true; }));
        document.jobs().cancel();  // Wins over a landing not yet run.
        QVERIFY(wait_for_job(document));
        QVERIFY(!landed);
        QCOMPARE(last_logged(*panel), u"Cancelled"_s);

        // What the job runs, stopped: whenever a cancel comes before the
        // file is written, there is none.
        const QString stopped_path = directory.filePath(u"stopped.stl"_s);
        const std::vector<geometry::ObjectId> ids{document.document().model().objects().front().id};
        const auto order = print_order(document.document(), ids, PrintScope::Chosen, stopped_path);
        QVERIFY(order.has_value());
        const std::array shapes{document.document().model().objects().front().shape};
        std::stop_source source;
        source.request_stop();
        const geometry::Interrupt interrupt{source.get_token()};
        const auto stopped =
            print_shapes(shapes, *order, stopped_path, geometry::PrintOptions{}, interrupt);
        QVERIFY(!stopped.has_value());
        QVERIFY(stopped.error().kind == geometry::GeometryErrorKind::Cancelled);
        QVERIFY(!QFileInfo::exists(stopped_path));
    }

    // A command that waits could finish no edit while the job runs, and would
    // take the Esc that cancels the job: it ends as the job starts (#156).
    void a_print_export_ends_the_command_that_waits() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        add_beads(document, 10);
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        panel->run(u"box"_s);  // Waits for its arguments.
        QVERIFY(panel->waiting());
        // One that is refused starts no job, and leaves the command be.
        QVERIFY(!window.print_to(directory.filePath(u"beads.step"_s), geometry::PrintOptions{}));
        QVERIFY(panel->waiting());
        QVERIFY(window.print_to(directory.filePath(u"beads.stl"_s), geometry::PrintOptions{}));
        QVERIFY(!panel->waiting());
        QVERIFY(document.busy());
        QVERIFY(panel->escape());  // The first one reaches the job.
        QVERIFY(wait_for_job(document));
        QCOMPARE(last_logged(*panel), u"Cancelled"_s);
    }

    // A cancel that comes after the worker has written the file, but before
    // its landing runs, still leaves the file that was there: the landing,
    // which the cancel drops, is what puts the new one in place. The UI
    // thread is held here, its events unread, until the file is written.
    void a_late_cancel_keeps_the_old_file() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        add_beads(document, 2);
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        const QString path = directory.filePath(u"beads.stl"_s);
        const QByteArray old{"an older print"};
        {
            QFile file{path};
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(old), old.size());
        }
        const auto contents = [&path] {
            QFile file{path};
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
        };
        // Written: over the old file, or whole in a folder beside it (the
        // worker's own `.tmp` aside). Failed: a folder was there and is
        // gone with nothing written, as when the job ends without a file.
        enum class Print : std::uint8_t { Waiting, Written, Failed };
        bool seen_folder = false;
        const auto state = [&] {
            if (contents() != old) {
                return Print::Written;
            }
            std::error_code error;
            bool folder = false;
            for (std::filesystem::directory_iterator at{to_path(directory.path()), error}, end;
                 !error && at != end; at.increment(error)) {
                if (at->is_directory(error)) {
                    folder = true;
                    if (std::filesystem::is_regular_file(at->path() / "beads.stl", error)) {
                        return Print::Written;
                    }
                }
            }
            seen_folder = seen_folder || folder;
            return seen_folder && !folder ? Print::Failed : Print::Waiting;
        };

        bool landed = false;
        QVERIFY(window.print_to(path, geometry::PrintOptions{},
                                [&landed](const PrintExport& /*written*/) { landed = true; }));
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::hours{1};
        Print seen = state();
        while (seen == Print::Waiting && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
            seen = state();
        }
        QVERIFY2(seen == Print::Written, "the job ended, or ran out of time, without writing");
        document.jobs().cancel();
        QVERIFY(wait_for_job(document));
        QVERIFY(!landed);
        QCOMPARE(last_logged(*panel), u"Cancelled"_s);
        QCOMPARE(contents(), old);
        QCOMPARE(QDir(directory.path())
                     .entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
                 QStringList{u"beads.stl"_s});
    }

    // The track's end-to-end check (m3a, plan §Verification), headless:
    // a US 7 comfort shank cast in 18k yellow gold, three round brilliants
    // clicked onto its top, their cutters taken out of it; Properties gives
    // each gem's carat and the shank's weight; every step undoes and redoes;
    // Save, New and Open give the same objects, roles and layers; Export for
    // Printing passes, leaves the gems out and reports the weight.
    void track_end_to_end() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        const auto objects = [&document] { return document.document().model().objects(); };
        const auto ids_where = [&objects](auto&& keep) {
            std::vector<geometry::ObjectId> ids;
            for (const geometry::Object& object : objects()) {
                if (keep(object)) {
                    ids.push_back(object.id);
                }
            }
            return ids;
        };
        // A boolean's result takes its target's name and goes last.
        const auto the_shank = [&objects]() -> const geometry::Object& {
            const auto all = objects();
            const auto found =
                std::ranges::find(all, std::string{"Shank"}, &geometry::Object::name);
            if (found == all.end()) {
                qFatal("No shank");
                std::unreachable();
            }
            return *found;
        };

        type_line(*panel, u"ring shank us 7 comfort 3 1.8"_s);
        QCOMPARE(objects().size(), 1U);
        const geometry::ObjectId shank = objects().front().id;
        document.set_selection(std::array{shank});
        type_line(*panel, u"metal 18k-yellow"_s);
        QCOMPARE(last_logged(*panel), u"1 object is now 18k yellow gold"_s);

        type_line(*panel, u"gem round 1.5"_s);
        QVERIFY(panel->waiting());
        for (const float x : {-1.8F, 0.0F, 1.8F}) {
            QVERIFY(panel->take_click(click_from_above(x, 0.0F)));
            QVERIFY2(last_logged(*panel).startsWith(u"Added Round 1.50 mm Diamond"_s),
                     qPrintable(last_logged(*panel)));
        }
        type_line(*panel, QString{});
        QCOMPARE(last_logged(*panel), u"Finished: 3 placed"_s);
        const auto gems = ids_where([](const geometry::Object& object) {
            return std::holds_alternative<core::Gem>(object.role);
        });
        QCOMPARE(gems.size(), 3U);
        for (const geometry::ObjectId gem : gems) {
            // On the shank's top, which is 1.8 mm out from US 7's inside.
            const auto& placed =
                std::get<core::Gem>(document.document().model().object(gem)->get().role);
            QVERIFY(placed.frame().origin().z > 9.0);
            QVERIFY(placed.frame().z().z > 0.9);
        }

        document.set_selection(gems);
        type_line(*panel, u"cutter"_s);
        QVERIFY(wait_for_job(document));
        QCOMPARE(last_logged(*panel), u"Added 3 cutters"_s);
        std::vector<geometry::ObjectId> difference{shank};
        for (const geometry::ObjectId cutter : ids_where([](const geometry::Object& object) {
                 return object.name.starts_with("Cutter");
             })) {
            difference.push_back(cutter);
        }
        QCOMPARE(difference.size(), 4U);
        document.set_selection(difference);
        const double whole = geometry::volume(objects().front().shape).value_or(0.0);
        type_line(*panel, u"difference"_s);
        QVERIFY(wait_for_job(document));
        QCOMPARE(last_logged(*panel), u"Took 3 tools from the target"_s);
        QCOMPARE(objects().size(), 4U);  // The shank and its three gems.
        const geometry::Object& cut = the_shank();
        QCOMPARE(cut.name, std::string{"Shank"});
        QVERIFY(cut.role == core::ObjectRole{core::Metal{.alloy = core::Alloy::Gold18kYellow}});
        QVERIFY(geometry::volume(cut.shape).value_or(whole) < whole);  // Seats were cut.

        const QLocale locale;
        for (const geometry::ObjectId gem : gems) {
            document.set_selection(std::array{gem});
            const auto& stone =
                std::get<core::Gem>(document.document().model().object(gem)->get().role);
            QCOMPARE(properties_text(window, u"properties_carat"_s),
                     u"%1 ct"_s.arg(locale.toString(core::estimate_carat(stone).value(), 'f', 3)));
        }
        const geometry::ObjectId cast = the_shank().id;
        document.set_selection(std::array{cast});
        const QString weight = weight_of(the_shank().shape, core::Alloy::Gold18kYellow);
        QCOMPARE(properties_text(window, u"properties_weight"_s), u"%1 g"_s.arg(weight));

        // Every step: the shank, its metal, three gems, the cutters and the
        // difference.
        const auto made = named_roles(document);
        const std::size_t layers = document.document().layers().layers().size();
        int steps = 0;
        while (document.document().can_undo()) {
            document.undo();
            ++steps;
        }
        QCOMPARE(steps, 7);
        QVERIFY(objects().empty());
        while (document.document().can_redo()) {
            document.redo();
        }
        QVERIFY(named_roles(document) == made);
        QCOMPARE(document.document().layers().layers().size(), layers);

        const QString design = directory.filePath(u"ring.lilivy"_s);
        QVERIFY(window.save_to(design));
        QAction* new_action = menu_action(window, u"file"_s, u"new"_s);
        QVERIFY(new_action != nullptr);
        new_action->trigger();  // Saved: nothing to ask.
        QVERIFY(objects().empty());
        QVERIFY(opened_from(window, document, design));
        QVERIFY(named_roles(document) == made);
        QCOMPARE(document.document().layers().layers().size(), layers);
        QVERIFY(document.document().layers().id_of(kGemsLayer).has_value());

        document.select_none();
        const auto printed = printed_to(window, document, directory.filePath(u"ring.stl"_s),
                                        geometry::PrintOptions{});
        QVERIFY2(printed.has_value(), qPrintable(window.statusBar()->currentMessage()));
        QCOMPARE(printed->report.solids, 1U);
        QCOMPARE(printed->gems_left_out, 3U);
        QCOMPARE(printed->metal_objects, 1U);
        const QString summary = print_summary(*printed);
        QVERIFY2(summary.contains(u"Metal: %1 g cast"_s.arg(weight)), qPrintable(summary));
        QVERIFY2(summary.contains(u"3 gems left out"_s), qPrintable(summary));
        const double designed = geometry::volume(the_shank().shape).value_or(0.0);
        QVERIFY(std::abs(printed->report.volume - designed) < designed * 1e-2);
    }

    // The application starts with an empty document, saved as it is, under
    // no file (#57); the File menu has its four actions.
    void starts_empty_and_untitled() {
        DocumentController document;
        MainWindow window(document);
        QVERIFY(document.document().model().objects().empty());
        QVERIFY(document.document().is_clean());
        QVERIFY(window.file_path().isEmpty());
        QCOMPARE(shown_title(window), u"Untitled — Lilivy"_s);
        for (const QString& name : {u"new"_s, u"open"_s, u"save"_s, u"save_as"_s}) {
            QVERIFY2(menu_action(window, u"file"_s, name) != nullptr, qPrintable(name));
        }
        QCOMPARE(menu_action(window, u"file"_s, u"save_as"_s)->shortcut(),
                 QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    }

    // A file opened over a document whose ids and revisions match its own
    // (both start at 0) is read whole: every view reads its sphere, which
    // Properties measures, rather than keeping the box it held under (0, 0).
    void open_reads_the_new_document_whole() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(u"ball.lilivy"_s);
        auto sphere = geometry::make_sphere(core::Point3{0.0, 0.0, 0.0}, core::Millimetres{2.0});
        QVERIFY(sphere.has_value());
        const auto sphere_volume = geometry::volume(*sphere);
        QVERIFY(sphere_volume.has_value());
        {
            geometry::Document ball;
            auto add = geometry::Edit::add_object("Ball", core::LayerTable::kDefaultLayer, *sphere,
                                                  core::Millimetres{0.1});
            QVERIFY(add.has_value());
            QVERIFY(ball.push(*std::move(add)).has_value());
            QVERIFY(geometry::save_document(to_path(path), ball).has_value());
        }

        DocumentController document;
        MainWindow window(document);
        add_cube(document, 2.0);
        const auto views = {core::StandardView::Top, core::StandardView::Front,
                            core::StandardView::Right, core::StandardView::Perspective};
        for (const auto view : views) {
            QCOMPARE(window.viewports().viewport(view).reads(), 1U);
        }
        document.select_all();
        const QLocale locale;
        QCOMPARE(properties_text(window, u"properties_volume"_s),
                 u"%1 mm³"_s.arg(locale.toString(8.0, 'f', 3)));

        QVERIFY(opened_from(window, document, path));
        QCOMPARE(window.statusBar()->currentMessage(), u"Opened ball.lilivy"_s);
        QCOMPARE(window.file_path(), path);
        QCOMPARE(shown_title(window), u"ball.lilivy — Lilivy"_s);
        QVERIFY(document.selection().ids().empty());
        const auto objects = document.document().model().objects();
        QCOMPARE(objects.size(), 1U);
        QCOMPARE(objects.front().name, std::string{"Ball"});
        for (const auto view : views) {
            QCOMPARE(window.viewports().viewport(view).reads(), 2U);
            QCOMPARE(window.viewports().viewport(view).item_count(), 1U);
        }
        QVERIFY(!menu_action(window, u"edit"_s, u"undo"_s)->isEnabled());
        document.select_all();
        QCOMPARE(properties_text(window, u"properties_volume"_s),
                 u"%1 mm³"_s.arg(locale.toString(*sphere_volume, 'f', 3)));
    }

    // File > Open reads every version of the format the program has
    // written (ADR021), and Properties shows the gem a version 4 file
    // keeps as a gem.
    void open_reads_every_golden_file() {
        DocumentController document;
        MainWindow window(document);
        for (const auto* name : {"v1.lilivy", "v2.lilivy", "v3.lilivy", "v4.lilivy"}) {
            const QString path =
                QString::fromUtf8(LILIVY_TEST_DATA_DIR "/native/") + QString::fromUtf8(name);
            QVERIFY2(opened_from(window, document, path), name);
            QVERIFY2(!document.document().model().objects().empty(), name);
        }
        const auto objects = document.document().model().objects();
        const auto stone = std::ranges::find_if(objects, [](const geometry::Object& object) {
            return std::holds_alternative<core::Gem>(object.role);
        });
        QVERIFY(stone != objects.end());
        const geometry::ObjectId stone_id = stone->id;
        const core::Gem gem = std::get<core::Gem>(stone->role);
        // The golden file hides the layer the gem is on, and a hidden
        // object cannot be selected.
        QVERIFY(document.push(geometry::Edit::set_layer_visible(stone->layer, true)));
        document.set_selection(std::array{stone_id});
        QCOMPARE(document.selection().ids().size(), 1U);
        QCOMPARE(properties_text(window, u"properties_cut"_s), u"Round"_s);
        QCOMPARE(properties_text(window, u"properties_material"_s), u"Ruby"_s);
        QCOMPARE(properties_text(window, u"properties_carat"_s),
                 u"%1 ct"_s.arg(QLocale().toString(core::estimate_carat(gem).value(), 'f', 3)));
    }

    // The open design stays until the new one is read whole, and for good if
    // Esc cancels; no command is left waiting meanwhile (#216).
    void an_opening_can_be_cancelled() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(u"beads.lilivy"_s);
        DocumentController document;
        MainWindow window(document);
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(panel != nullptr);
        add_beads(document, 10);
        QVERIFY(window.save_to(path));
        QAction* const new_action = menu_action(window, u"file"_s, u"new"_s);
        QVERIFY(new_action != nullptr);
        new_action->trigger();
        add_cube(document, 1.0);

        panel->run(u"box"_s);  // Waits for its arguments.
        QVERIFY(window.open_from(path));
        QVERIFY(!panel->waiting());
        QVERIFY(document.busy());
        QCOMPARE(window.statusBar()->currentMessage(), u"Opening beads.lilivy… (Esc cancels)"_s);
        QCOMPARE(document.document().model().objects().size(), 1U);
        QVERIFY(!window.open_from(path));  // One job at a time.
        QVERIFY(panel->escape());
        QVERIFY(wait_for_job(document));
        QCOMPARE(last_logged(*panel), u"Cancelled"_s);
        QCOMPARE(document.document().model().objects().size(), 1U);
        QVERIFY(window.file_path().isEmpty());
        QVERIFY(!document.document().is_clean());

        QVERIFY(opened_from(window, document, path));
        QCOMPARE(document.document().model().objects().size(), 10U);
        QCOMPARE(window.file_path(), path);
    }

    // The design that lands takes the open one's place under any dialog: Save
    // As would then write it over the file chosen for the other. So neither
    // dialog opens meanwhile.
    void no_dialog_writes_a_design_while_another_opens() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(u"beads.lilivy"_s);
        DocumentController document;
        MainWindow window(document);
        add_beads(document, 10);
        QVERIFY(window.save_to(path));
        for (const QString& name : {u"save_as"_s, u"export_for_printing"_s}) {
            QVERIFY(window.open_from(path));
            QAction* const action = menu_action(window, u"file"_s, name);
            QVERIFY2(!opens_a_dialog([action] { action->trigger(); }), qPrintable(name));
            QCOMPARE(window.statusBar()->currentMessage(), busy_refusal(u"Open"_s));
            QVERIFY(wait_for_job(document));
        }
    }

    // A file that cannot be opened is reported, and the open document stays.
    void refused_open_keeps_the_document() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        add_cube(document, 1.0);
        QVERIFY(!opened_from(window, document, directory.filePath(u"missing.lilivy"_s)));
        QVERIFY(window.statusBar()->currentMessage().contains(u"missing.lilivy"_s));
        // A design under another name: Save could never write it back.
        const QString other = directory.filePath(u"ring.bak"_s);
        QVERIFY(geometry::save_document(to_path(other), geometry::Document{}).has_value());
        QVERIFY(!opened_from(window, document, other));
        QCOMPARE(window.statusBar()->currentMessage(), u"ring.bak: a design is a .lilivy file"_s);
        QCOMPARE(document.document().model().objects().size(), 1U);
        QVERIFY(window.file_path().isEmpty());
    }

    // The title's star says the document holds changes not saved: after an
    // edit, not after the save, again after an undo past the save, and not
    // after the redo back to it.
    void title_marks_unsaved_changes() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(u"ring.lilivy"_s);
        DocumentController document;
        MainWindow window(document);
        add_cube(document, 1.0);
        QCOMPARE(shown_title(window), u"Untitled* — Lilivy"_s);
        QVERIFY(window.save_to(path));
        QCOMPARE(window.statusBar()->currentMessage(), u"Saved to ring.lilivy"_s);
        QCOMPARE(shown_title(window), u"ring.lilivy — Lilivy"_s);
        document.undo();
        QCOMPARE(shown_title(window), u"ring.lilivy* — Lilivy"_s);
        document.redo();
        QCOMPARE(shown_title(window), u"ring.lilivy — Lilivy"_s);
        add_cube(document, 2.0);
        QCOMPARE(shown_title(window), u"ring.lilivy* — Lilivy"_s);
        // File > Save writes to the design's own file, asking nothing.
        menu_action(window, u"file"_s, u"save"_s)->trigger();
        QCOMPARE(shown_title(window), u"ring.lilivy — Lilivy"_s);
        const auto read = geometry::load_document(to_path(path), core::Millimetres{0.1});
        QVERIFY(read.has_value());
        QCOMPARE(read->model().objects().size(), 2U);
    }

    // A save that fails says why, naming the file, and leaves the document
    // unsaved under the file it had. A name of another kind of file is
    // refused before anything is written: Open would not list it, and
    // Import would misread it.
    void refused_save_is_reported() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        add_cube(document, 1.0);
        QVERIFY(!window.save_to(directory.filePath(u"no/such/folder/ring.lilivy"_s)));
        QVERIFY(window.statusBar()->currentMessage().contains(u"ring.lilivy"_s));
        const QString step = directory.filePath(u"ring.step"_s);
        QVERIFY(!window.save_to(step));
        QCOMPARE(window.statusBar()->currentMessage(), u"ring.step: a design is a .lilivy file"_s);
        QVERIFY(!QFileInfo::exists(step));
        QVERIFY(!document.document().is_clean());
        QVERIFY(window.isWindowModified());
        QVERIFY(window.file_path().isEmpty());
        QCOMPARE(shown_title(window), u"Untitled* — Lilivy"_s);
        // The extension in any case.
        QVERIFY(window.save_to(directory.filePath(u"RING.LILIVY"_s)));
        QVERIFY(!window.isWindowModified());
    }

    // File > New on a document with unsaved changes asks first: Cancel
    // keeps it, Discard empties it, under no file. On a saved one it asks
    // nothing.
    void new_asks_before_discarding() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QAction* new_action = menu_action(window, u"file"_s, u"new"_s);
        QVERIFY(new_action != nullptr);
        QVERIFY(window.save_to(directory.filePath(u"ring.lilivy"_s)));
        add_cube(document, 1.0);
        {
            const Answer cancel(QMessageBox::Cancel);
            new_action->trigger();
            QVERIFY(cancel.asked());
        }
        QCOMPARE(document.document().model().objects().size(), 1U);
        QCOMPARE(shown_title(window), u"ring.lilivy* — Lilivy"_s);
        {
            const Answer discard(QMessageBox::Discard);
            new_action->trigger();
            QVERIFY(discard.asked());
        }
        QVERIFY(document.document().model().objects().empty());
        QVERIFY(!document.document().can_undo());
        QVERIFY(window.file_path().isEmpty());
        QCOMPARE(shown_title(window), u"Untitled — Lilivy"_s);
        {
            const Answer none(QMessageBox::Discard);
            new_action->trigger();
            QVERIFY(!none.asked());
        }
    }

    // Closing the window with unsaved changes asks first: Cancel keeps it
    // open, Save writes the design's file and closes it.
    void close_asks_before_discarding() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(u"ring.lilivy"_s);
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.save_to(path));
        add_cube(document, 1.0);
        {
            const Answer cancel(QMessageBox::Cancel);
            QVERIFY(!window.close());
            QVERIFY(cancel.asked());
        }
        QVERIFY(window.isVisible());
        {
            const Answer save(QMessageBox::Save);
            QVERIFY(window.close());
            QVERIFY(save.asked());
        }
        QVERIFY(document.document().is_clean());
        const auto read = geometry::load_document(to_path(path), core::Millimetres{0.1});
        QVERIFY(read.has_value());
        QCOMPARE(read->model().objects().size(), 1U);
    }

    // Save As then Open gives the same layers and objects back, in a
    // document with no history, saved.
    void save_as_then_open_round_trips() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = directory.filePath(u"ring.lilivy"_s);
        DocumentController document;
        MainWindow window(document);
        const core::Rgb gold{.red = 212, .green = 175, .blue = 55};
        QVERIFY(document.push(geometry::Edit::add_layer("Metal", gold)));
        const core::LayerId metal = document.document().layers().layers().back().id;
        QVERIFY(document.push(geometry::Edit::set_current_layer(metal)));
        add_cube(document, 3.0);
        QVERIFY(window.save_to(path));

        QVERIFY(opened_from(window, document, path));
        const geometry::Document& read = document.document();
        QVERIFY(read.is_clean());
        QVERIFY(!read.can_undo());
        QCOMPARE(read.layers().layers().size(), 2U);
        const auto read_metal = read.layers().id_of("Metal");
        QVERIFY(read_metal.has_value());
        QCOMPARE(read.layers().layer(*read_metal)->get().colour, gold);
        QCOMPARE(read.layers().current(), *read_metal);
        const auto objects = read.model().objects();
        QCOMPARE(objects.size(), 1U);
        QCOMPARE(objects.front().layer, *read_metal);
        QCOMPARE(shown_title(window), u"ring.lilivy — Lilivy"_s);
    }

    // A design whose full path is as long as Windows takes, so that a file
    // made beside it is longer, or longer itself: saved, exported and read
    // back like any other (#141). Only Windows has such a limit.
    void a_file_deep_in_folders_is_written_and_read() {
        for (const qsizetype length : {250, 330}) {
            QTemporaryDir directory;
            QVERIFY(directory.isValid());
            constexpr qsizetype kFile = 12;  // `/ring.lilivy`, the longest name.
            QString folder = directory.path();
            while (folder.size() + kFile < length) {
                constexpr qsizetype kStep = 40;
                const qsizetype left = length - kFile - folder.size() - 1;
                folder += u'/' + QString(std::clamp<qsizetype>(left, 1, kStep), u'd');
            }
            QVERIFY(QDir{}.mkpath(folder));
            DocumentController document;
            MainWindow window(document);
            add_cube(document, 3.0);

            const QString design = folder + u"/ring.lilivy"_s;
            QVERIFY2(window.save_to(design), qPrintable(window.statusBar()->currentMessage()));
            QVERIFY2(opened_from(window, document, design),
                     qPrintable(window.statusBar()->currentMessage()));
            QCOMPARE(document.document().model().objects().size(), 1U);
            QVERIFY(
                printed_to(window, document, folder + u"/print.stl"_s, geometry::PrintOptions{}));
            for (const QString& name : {u"/ring.step"_s, u"/ring.stl"_s, u"/ring.3dm"_s}) {
                const QString file = folder + name;
                QVERIFY2(window.export_to(file, false),
                         qPrintable(window.statusBar()->currentMessage()));
                QVERIFY(wait_for_job(document));
                QVERIFY(imported_from(window, document, file));
                QVERIFY2(window.statusBar()->currentMessage().startsWith(u"Imported "_s),
                         qPrintable(window.statusBar()->currentMessage()));
            }
        }
    }

    // An edit the document refuses is reported in the status bar.
    void refused_edit_is_reported() {
        DocumentController document;
        MainWindow window(document);
        QVERIFY(!document.push(geometry::Edit::remove_layer(core::LayerTable::kDefaultLayer)));
        QCOMPARE(window.statusBar()->currentMessage(),
                 describe(geometry::EditError{core::LayerError::LastLayer}));
    }

    // The Command dock's Osnap row has every kind on at first; a toggle
    // turns its kind off for the command panel at once, and for the next
    // window, which reads it back from the settings.
    void osnap_bar_turns_kinds_off_and_remembers() {
        const auto end_button = [](const MainWindow& window) {
            auto* button = window.findChild<QToolButton*>(u"osnap_end"_s);
            if (button == nullptr) {
                qFatal("The window has no osnap_end");
            }
            return button;
        };
        {
            DocumentController document;
            MainWindow window(document);
            auto* panel = window.findChild<CommandPanel*>();
            QVERIFY(panel != nullptr);
            QVERIFY(panel->snap_kinds() == core::SnapKindSet::all());
            QToolButton* end = end_button(window);
            QVERIFY(end->isChecked());
            end->click();
            QVERIFY(!panel->snap_kinds().contains(core::SnapKind::End));
            QVERIFY(panel->snap_kinds().contains(core::SnapKind::Mid));
        }
        {
            DocumentController document;
            MainWindow window(document);
            auto* panel = window.findChild<CommandPanel*>();
            QVERIFY(panel != nullptr);
            QVERIFY(!panel->snap_kinds().contains(core::SnapKind::End));
            QToolButton* end = end_button(window);
            QVERIFY(!end->isChecked());
            end->click();  // Back on, for the tests that follow.
            QVERIFY(panel->snap_kinds() == core::SnapKindSet::all());
        }
    }

    // Every status-bar switch, and Show Grid, starts at its default; each
    // one changed applies at once, and the next window reads it back from
    // the settings and applies it too. The step chips are enabled only
    // while Grid Snap is on, and one step is checked at a time.
    void status_toggles_are_remembered() {
        {
            DocumentController document;
            MainWindow window(document);
            auto* panel = window.findChild<CommandPanel*>();
            auto* gumball = window.findChild<Gumball*>();
            QVERIFY(panel != nullptr && gumball != nullptr);
            QVERIFY(chip(window, u"status_osnap"_s).isChecked());
            QVERIFY(chip(window, u"status_gumball"_s).isChecked());
            QVERIFY(!chip(window, u"status_grid_snap"_s).isChecked());
            QVERIFY(!chip(window, u"status_ortho"_s).isChecked());
            QVERIFY(chip(window, u"status_step_0_5"_s).isChecked());
            QVERIFY(!chip(window, u"status_step_0_5"_s).isEnabled());
            QVERIFY(!panel->grid_snap().has_value());
            QVERIFY(!panel->ortho());
            QAction* show_grid = menu_action(window, u"view"_s, u"show_grid"_s);
            QVERIFY(show_grid != nullptr);
            QVERIFY(show_grid->isChecked());
            QVERIFY(window.viewports().viewport(core::StandardView::Top).construction_grid());

            chip(window, u"status_osnap"_s).click();
            chip(window, u"status_gumball"_s).click();
            chip(window, u"status_grid_snap"_s).click();
            QVERIFY(chip(window, u"status_step_0_25"_s).isEnabled());
            chip(window, u"status_step_0_25"_s).click();
            QVERIFY(!chip(window, u"status_step_0_5"_s).isChecked());
            chip(window, u"status_ortho"_s).click();
            show_grid->trigger();
            QVERIFY(panel->snap_kinds() == core::SnapKindSet::none());
            QVERIFY(!gumball->gumball_enabled());
            QVERIFY(panel->grid_snap() == core::GridStep::Quarter);
            QVERIFY(panel->ortho());
            QVERIFY(!window.viewports().viewport(core::StandardView::Right).construction_grid());
        }
        {
            DocumentController document;
            MainWindow window(document);
            auto* panel = window.findChild<CommandPanel*>();
            auto* gumball = window.findChild<Gumball*>();
            QVERIFY(panel != nullptr && gumball != nullptr);
            QVERIFY(!chip(window, u"status_osnap"_s).isChecked());
            QVERIFY(!chip(window, u"status_gumball"_s).isChecked());
            QVERIFY(chip(window, u"status_grid_snap"_s).isChecked());
            QVERIFY(chip(window, u"status_step_0_25"_s).isChecked());
            QVERIFY(chip(window, u"status_step_0_25"_s).isEnabled());
            QVERIFY(chip(window, u"status_ortho"_s).isChecked());
            QVERIFY(panel->snap_kinds() == core::SnapKindSet::none());
            QVERIFY(!gumball->gumball_enabled());
            QVERIFY(panel->grid_snap() == core::GridStep::Quarter);
            QVERIFY(panel->ortho());
            QAction* show_grid = menu_action(window, u"view"_s, u"show_grid"_s);
            QVERIFY(show_grid != nullptr);
            QVERIFY(!show_grid->isChecked());
            QVERIFY(!window.viewports().viewport(core::StandardView::Front).construction_grid());

            // Back to the defaults, for the tests that follow.
            chip(window, u"status_osnap"_s).click();
            chip(window, u"status_gumball"_s).click();
            chip(window, u"status_step_0_5"_s).click();
            chip(window, u"status_grid_snap"_s).click();
            chip(window, u"status_ortho"_s).click();
            show_grid->trigger();
            QVERIFY(panel->snap_kinds() == core::SnapKindSet::all());
            QVERIFY(gumball->gumball_enabled());
            QVERIFY(!panel->grid_snap().has_value());
            QVERIFY(!panel->ortho());
        }
    }

    // View > Theme lists the five themes, the one in use checked; choosing
    // one changes the application at once and is kept for the next start.
    void theme_menu_changes_and_keeps_the_theme() {
        auto* const app = qobject_cast<QApplication*>(QCoreApplication::instance());
        QVERIFY(app != nullptr);
        const auto back_to_green = qScopeGuard([app] { set_theme(*app, Theme::Green); });
        DocumentController document;
        MainWindow window(document);
        const auto* const menu = window.findChild<QMenu*>(u"theme"_s);
        QVERIFY(menu != nullptr);
        QCOMPARE(menu->actions().size(), static_cast<qsizetype>(kThemes.size()));
        QAction* const green = menu_action(window, u"theme"_s, u"theme_green"_s);
        QAction* const light = menu_action(window, u"theme"_s, u"theme_light"_s);
        QVERIFY(green != nullptr && light != nullptr);
        QVERIFY(green->isChecked());
        QVERIFY(!light->isChecked());

        light->trigger();
        QCOMPARE(current_theme(), Theme::Light);
        QCOMPARE(window.palette().color(QPalette::Window), qcolour(Token::BgPanel));
        QVERIFY(light->isChecked());
        QVERIFY(!green->isChecked());
        QCOMPARE(QSettings{}.value(kThemeSetting).toString(), u"light"_s);
    }

    // The status bar shows where a click under the cursor would put a
    // point, Grid Snap included, and nothing once the cursor has left the
    // views; and the current layer's name, elided when long, after every
    // change to the document.
    void status_bar_shows_coordinates_and_layer() {
        DocumentController document;
        MainWindow window(document);
        auto* coordinates = window.findChild<QLabel*>(u"status_coordinates"_s);
        auto* layer = window.findChild<QLabel*>(u"status_layer"_s);
        auto* panel = window.findChild<CommandPanel*>();
        QVERIFY(coordinates != nullptr && layer != nullptr && panel != nullptr);
        QVERIFY(coordinates->text().isEmpty());
        QCOMPARE(layer->text(), u"Default"_s);

        Q_EMIT window.viewports().hovered(top_click(3.2F, 1.7F));
        QCOMPARE(coordinates->text(), u"x 3.200 y 1.700 z 0.000"_s);
        // Grid Snap turned on with the cursor still: the readout follows.
        panel->set_grid_snap(core::GridStep::Half);
        QCOMPARE(coordinates->text(), u"x 3.000 y 1.500 z 0.000"_s);
        panel->set_grid_snap(std::nullopt);
        Q_EMIT window.viewports().hover_left();
        QVERIFY(coordinates->text().isEmpty());

        // Ortho squares the readout only while a click would answer the
        // command: a line's second point, not a circle's radius.
        panel->set_ortho(true);
        panel->run(u"circle"_s);
        QVERIFY(panel->take_click(top_click(1.0F, 1.5F)));
        Q_EMIT window.viewports().hovered(top_click(4.25F, 2.0F));
        QCOMPARE(coordinates->text(), u"x 4.250 y 2.000 z 0.000"_s);
        panel->run(u"line"_s);
        QVERIFY(panel->take_click(top_click(1.0F, 1.5F)));
        Q_EMIT window.viewports().hovered(top_click(4.25F, 2.0F));
        QCOMPARE(coordinates->text(), u"x 4.250 y 1.500 z 0.000"_s);
        panel->set_ortho(false);
        panel->run(u"select none"_s);  // Cancels the line.

        panel->run(u"layer new Gold"_s);
        panel->run(u"layer current Gold"_s);
        QCOMPARE(layer->text(), u"Gold"_s);
        const QString long_name(60, u'W');
        panel->run(u"layer new "_s + long_name);
        panel->run(u"layer current "_s + long_name);
        QVERIFY(layer->text().endsWith(QChar(0x2026)));
        QVERIFY(layer->text().size() < long_name.size());
        QVERIFY(layer->toolTip().contains(long_name));
    }
};

}  // namespace

std::unique_ptr<QObject> make_main_window_tests() { return std::make_unique<MainWindowTest>(); }

}  // namespace lilivy::ui::test

#include "main_window_test.moc"
