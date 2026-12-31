// SPDX-License-Identifier: GPL-3.0-or-later
// The Render dock and the `render` command, with the stand-in for Blender
// (fake_blender.cpp).
#include "lilivy/ui/render_panel.hpp"

#include <kddockwidgets/qtwidgets/views/DockWidget.h>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QByteArray>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QMessageBox>
#include <QObject>
#include <QPlainTextEdit>
#include <QPoint>
#include <QPointF>
#include <QProgressBar>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QSize>
#include <QSpinBox>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>
#include <QWidget>
#include <QtLogging>

#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "environment.hpp"
#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/ui/blender.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/main_window.hpp"
#include "lilivy/ui/render_batch.hpp"
#include "lilivy/ui/render_studio.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"
#include "wait_for_job.hpp"
#include "window_steps.hpp"

namespace lilivy::ui::test {
namespace {

using KDDockWidgets::QtWidgets::DockWidget;
using namespace Qt::StringLiterals;
using Phase = RenderStudio::Phase;

constexpr auto kBehaviour = "LILIVY_FAKE_BLENDER";
/// How long to wait for a render, in milliseconds: no test asserts how long
/// one took.
constexpr int kPatience = 300'000;

QString fake_blender() { return QString::fromUtf8(LILIVY_FAKE_BLENDER_PATH); }

void add_cube(DocumentController& document) {
    constexpr core::Millimetres kSide{1.0};
    const auto box = geometry::make_box(kSide, kSide, kSide);
    auto add = geometry::Edit::add_object("Box", document.document().layers().current(),
                                          box.value(), core::Millimetres{0.1});
    if (!document.push(std::move(add).value())) {
        qFatal("Cannot add a cube");
    }
}

/// The widget named `name` in `parent`.
template <typename Widget>
Widget& child(const QWidget& parent, const QString& name) {
    auto* found = parent.findChild<Widget*>(name);
    if (found == nullptr) {
        qFatal("There is no %s", qUtf8Printable(name));
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return *found;
}

/// The action named `name` in `menu`.
QAction& menu_action(const QMenu& menu, const QString& name) {
    for (QAction* action : menu.actions()) {
        if (action->objectName() == name) {
            return *action;
        }
    }
    qFatal("The menu has no %s", qUtf8Printable(name));
    std::unreachable();
}

bool wait_for(const RenderStudio& studio, Phase phase) {
    return QTest::qWaitFor([&studio, phase] { return studio.phase() == phase; }, kPatience);
}

/// Chooses, as a user does, the option of `box` whose word is `word`.
void choose(QComboBox& box, const QString& word) {
    box.setCurrentIndex(box.findData(word));
    Q_EMIT box.activated(box.currentIndex());
}

/// Runs `open`, which asks for a file with a dialog, and answers `path`.
template <typename Open>
bool answer_file(const QString& path, const Open& open) {
    const bool native = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    const auto restore = qScopeGuard(
        [native] { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });
    bool answered = false;
    QTimer answer;
    answer.setInterval(0);
    QObject::connect(&answer, &QTimer::timeout, &answer, [&answer, &answered, &path] {
        auto* files = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if (files == nullptr) {
            return;
        }
        answer.stop();
        files->selectFile(path);
        QDialog& dialog = *files;  // Its `accept` is protected, QDialog's not.
        dialog.accept();
        answered = true;
    });
    answer.start();
    open();
    return answered;
}

/// Runs `open`, and answers `button` to the question named `name` if it asks
/// it: whether it did.
template <typename Open>
bool answer_question(const QString& name, QMessageBox::StandardButton button, const Open& open) {
    bool asked = false;
    QTimer answer;
    answer.setInterval(0);
    QObject::connect(&answer, &QTimer::timeout, &answer, [&answer, &asked, &name, button] {
        auto* question = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (question != nullptr && question->objectName() == name) {
            answer.stop();
            asked = true;
            question->button(button)->click();
        }
    });
    answer.start();
    open();
    return asked;
}

/// Closes `window` and answers `button` to its question about the render that
/// runs: whether it asked.
bool answer_render_running(QMessageBox::StandardButton button, MainWindow& window) {
    return answer_question(u"render_running"_s, button, [&window] { window.close(); });
}

/// Ticks, or unticks, the metal of `list` whose word is `word`.
void tick(const QListWidget& list, const QString& word, bool on) {
    for (int index = 0; index < list.count(); ++index) {
        QListWidgetItem* item = list.item(index);
        if (item->data(Qt::UserRole).toString() == word) {
            item->setCheckState(on ? Qt::Checked : Qt::Unchecked);
            return;
        }
    }
    qFatal("There is no metal %s", qUtf8Printable(word));
}

/// A Render panel on a document of its own. Its Render button starts the
/// studio as the `render` command would.
struct Bench {
    DocumentController document;
    ViewportGrid grid;
    RenderStudio studio{document, grid};
    QAction render{u"Render"_s};
    RenderPanel panel{studio, render};

    Bench() {
        QObject::connect(&render, &QAction::triggered, &studio, [this] {
            StudioSettings settings = kept_studio_settings();
            if (take_word(settings, u"48x32"_s)) {
                studio.render(settings);
            }
        });
        panel.show();
    }

    [[nodiscard]] QString status() const { return child<QLabel>(panel, u"render_status"_s).text(); }
    [[nodiscard]] QPushButton& button(const QString& name) const {
        return child<QPushButton>(panel, name);
    }
    [[nodiscard]] QToolButton& start() const {
        return child<QToolButton>(panel, u"render_start"_s);
    }
    [[nodiscard]] const PictureView& picture() const {
        const auto* view =
            dynamic_cast<const PictureView*>(panel.findChild<QWidget*>(u"render_picture"_s));
        if (view == nullptr) {
            qFatal("There is no render_picture");
            std::unreachable();
        }
        return *view;
    }
};

class RenderPanelTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() {
        QSettings settings;
        settings.clear();
        settings.setValue(kBlenderSetting, fake_blender());
    }
    void cleanup() { QSettings{}.clear(); }

    // The panel -------------------------------------------------------------

    /// Each box sets its own choice, keeps it at once, and shows it again
    /// next time; a size that is not offered is shown too.
    void the_boxes_keep_what_they_are_set_to() {
        const QStringList names{u"render_view"_s,     u"render_size"_s,     u"render_quality"_s,
                                u"render_lighting"_s, u"render_backdrop"_s, u"render_finish"_s,
                                u"render_metal"_s};
        {
            const Bench bench;
            for (qsizetype index = 0; index < names.size(); ++index) {
                const StudioChoice choice = kStudioChoices.at(static_cast<std::size_t>(index));
                auto& box = child<QComboBox>(bench.panel, names.at(index));
                QCOMPARE(box.currentData().toString(),
                         studio_word(default_studio_settings(), choice));
                choose(box, studio_options(choice).back().word);
                QCOMPARE(studio_word(kept_studio_settings(), choice),
                         studio_options(choice).back().word);
            }
        }
        StudioSettings settings = kept_studio_settings();
        QVERIFY(take_word(settings, u"640x480"_s).has_value());
        keep_studio_settings(settings);
        const Bench again;
        QCOMPARE(child<QComboBox>(again.panel, u"render_size"_s).currentData().toString(),
                 u"640x480"_s);
        QCOMPARE(child<QComboBox>(again.panel, u"render_metal"_s).currentData().toString(),
                 studio_options(StudioChoice::Metal).back().word);
    }

    /// The wheel is for the panel, to scroll it: over a box it chooses nothing.
    void the_wheel_changes_no_setting() {
        const Bench bench;
        auto& box = child<QComboBox>(bench.panel, u"render_quality"_s);
        const QString before = box.currentData().toString();
        const QPointF centre(5.0, 5.0);
        QWheelEvent wheel(centre, box.mapToGlobal(centre), QPoint(), QPoint(0, -120), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&box, &wheel);
        QCOMPARE(box.currentData().toString(), before);
        QCOMPARE(studio_word(kept_studio_settings(), StudioChoice::Quality), before);
    }

    /// What can be pressed, and what is shown, from no picture to one.
    void the_panel_follows_a_render() {
        const Variable stall(kBehaviour, "stall");
        Bench bench;
        QVERIFY(bench.start().isVisible());
        QVERIFY(!bench.button(u"render_stop"_s).isVisible());
        QVERIFY(!bench.button(u"render_save"_s).isEnabled());
        auto& progress = child<QProgressBar>(bench.panel, u"render_progress"_s);
        QVERIFY(!progress.isVisible());

        bench.start().click();
        QCOMPARE(bench.status(), u"Nothing to render: the document is empty"_s);
        QVERIFY(bench.start().isVisible());

        add_cube(bench.document);
        bench.start().click();
        QCOMPARE(bench.status(),
                 u"Rendering 1 object; 1 with no metal of its own, shown in 18k yellow gold"_s);
        QVERIFY(!bench.start().isVisible());
        QVERIFY(bench.button(u"render_stop"_s).isVisible());
        QVERIFY(!bench.button(u"render_locate"_s).isEnabled());
        QVERIFY(progress.isVisible());
        QVERIFY(
            QTest::qWaitFor([&bench] { return !bench.picture().picture().isNull(); }, kPatience));
        QVERIFY(progress.value() > 0);
        QVERIFY(!bench.button(u"render_save"_s).isEnabled());
        const QImage preview = bench.picture().picture();

        bench.button(u"render_stop"_s).click();
        QVERIFY(wait_for(bench.studio, Phase::Idle));
        QCOMPARE(bench.status(), u"Stopped: the picture so far is kept"_s);
        QCOMPARE(bench.picture().picture(), preview);
        QVERIFY(bench.start().isVisible());
        QVERIFY(!progress.isVisible());
        QVERIFY(bench.button(u"render_save"_s).isEnabled());
        QVERIFY2(
            child<QLabel>(bench.panel, u"render_blender"_s).text().startsWith(u"Blender 5.3.1"_s),
            "The panel names no Blender");
    }

    /// The preview of a render that comes to nothing gives way to the picture
    /// there was.
    void a_failed_render_shows_the_last_picture_again() {
        Bench bench;
        add_cube(bench.document);
        bench.start().click();
        QVERIFY(wait_for(bench.studio, Phase::Idle));
        const QImage before = bench.picture().picture();
        QVERIFY(!before.isNull());
        const Variable crash(kBehaviour, "crash");
        const QSignalSpy previews(&bench.studio, &RenderStudio::previewed);
        bench.start().click();
        QVERIFY(wait_for(bench.studio, Phase::Idle));
        QVERIFY(!previews.isEmpty());
        QCOMPARE(bench.status(), u"Not rendered: Blender ended unexpectedly"_s);
        QCOMPARE(bench.picture().picture(), before);
    }

    void save_as_writes_the_file_chosen() {
        Bench bench;
        add_cube(bench.document);
        bench.start().click();
        QVERIFY(wait_for(bench.studio, Phase::Idle));
        const QTemporaryDir folder;
        // A name without a suffix is a picture's.
        QVERIFY(answer_file(folder.filePath(u"ring"_s),
                            [&bench] { bench.button(u"render_save"_s).click(); }));
        const QString path = folder.filePath(u"ring.png"_s);
        QCOMPARE(QImage(path).size(), QSize(48, 32));
        QCOMPARE(bench.status(), u"Saved %1"_s.arg(QDir::toNativeSeparators(path)));
    }

    /// With no Blender the panel says where to get one, until one is found.
    void a_missing_blender_is_located() {
        QSettings{}.setValue(kBlenderSetting, u"/no/such/blender"_s);
        Bench bench;
        const QString name = u"render_get_blender"_s;
        const auto& get = child<QLabel>(bench.panel, name);
        QVERIFY(!get.isVisible());
        bench.button(u"render_test"_s).click();
        QCOMPARE(bench.status(), u"Looking for Blender..."_s);
        QVERIFY(wait_for(bench.studio, Phase::Idle));
        QVERIFY(get.isVisible());
        QVERIFY(get.text().contains(u"https://www.blender.org/download/"_s));
        QCOMPARE(bench.status(), u"There is no Blender to render with: see below"_s);
        // The one chosen is the only one looked for: Test would find no other.
        QVERIFY2(get.text().contains(u"press Locate"_s), qPrintable(get.text()));

        QVERIFY(
            answer_file(fake_blender(), [&bench] { bench.button(u"render_locate"_s).click(); }));
        QVERIFY(wait_for(bench.studio, Phase::Idle));
        QVERIFY(!get.isVisible());
        QCOMPARE(QFileInfo(QSettings{}.value(kBlenderSetting).toString()),
                 QFileInfo(fake_blender()));
        QCOMPARE(child<QLabel>(bench.panel, u"render_blender"_s).text(), bench.status());
    }

    /// With none chosen, one installed since is found by looking again.
    void without_a_blender_chosen_the_advice_is_to_test() {
        QSettings{}.remove(kBlenderSetting);
        const Variable named("LILIVY_BLENDER", "/no/such/blender");
        const Bench bench;
        bench.button(u"render_test"_s).click();
        QVERIFY(wait_for(bench.studio, Phase::Idle));
        const QString name = u"render_get_blender"_s;
        const auto& get = child<QLabel>(bench.panel, name);
        QVERIFY2(get.text().contains(u"press Test"_s), qPrintable(get.text()));
    }

    /// A picture is drawn whole, in its own shape and in the middle, over
    /// chequers where it is see-through.
    void a_picture_is_drawn_whole() {
        PictureView view;
        view.resize(200, 200);
        QImage picture(100, 50, QImage::Format_ARGB32);
        picture.fill(Qt::red);
        for (int x = 50; x < 100; ++x) {
            for (int y = 0; y < 50; ++y) {
                picture.setPixelColor(x, y, Qt::transparent);
            }
        }
        view.show_picture(picture);
        const QImage drawn = view.grab().toImage();
        const qreal scale = drawn.devicePixelRatio();
        const auto at = [&drawn, scale](int x, int y) {
            return drawn.pixelColor(QPointF(x * scale, y * scale).toPoint());
        };
        QCOMPARE(at(20, 100), QColor(Qt::red));
        QCOMPARE(at(20, 60), QColor(Qt::red));
        QVERIFY(at(20, 40) != QColor(Qt::red));  // Above it.
        QVERIFY(at(20, 160) != QColor(Qt::red));
        // Two squares of the ground, side by side.
        QVERIFY(at(154, 104) != at(162, 104));
        view.show_picture({});
        QVERIFY(view.grab().toImage() != drawn);
    }

    /// A word too long for the dock, such as a Windows path, is cut off, and
    /// whole in the tooltip: it pushes nothing else out of sight.
    void a_long_path_does_not_widen_the_panel() {
        const QString folder = u"/tmp/<b>"_s + QString(300, u'w');
        BatchSettings settings = kept_batch_settings();
        settings.folder = folder;
        keep_batch_settings(settings);
        Bench bench;
        child<QToolButton>(bench.panel, u"batch_header"_s).click();
        bench.panel.resize(bench.panel.widget()->minimumSizeHint().width() + 40, 600);
        const auto fits = [&bench] {
            QCoreApplication::sendPostedEvents();
            return bench.panel.widget()->width() <= bench.panel.viewport()->width();
        };
        QVERIFY(fits());
        QVERIFY(bench.panel.width() < 600);  // Not wide enough for the path.
        const auto told_whole = [&bench](const QString& name) {
            const QString tip = child<QLabel>(bench.panel, name).toolTip();
            return tip.contains(QString(300, u'w')) && tip.contains(u"&lt;b&gt;"_s);
        };
        QVERIFY(told_whole(u"batch_folder"_s));
        Q_EMIT bench.studio.told(u"Saved "_s + folder);
        QVERIFY(fits());
        QCOMPARE(bench.status(), u"Saved "_s + folder);
        QVERIFY(told_whole(u"render_status"_s));
        Q_EMIT bench.studio.blender_missing(folder);
        QVERIFY(fits());
        QVERIFY(told_whole(u"render_blender"_s));
    }

    // The batch -------------------------------------------------------------

    /// The names that will be written are there before anything is rendered,
    /// and follow the boxes and the design's name; what is chosen is kept.
    void the_batch_shows_the_files_it_will_write() {
        Bench bench;
        auto& names = child<QPlainTextEdit>(bench.panel, u"batch_names"_s);
        QVERIFY(!names.isVisible());
        child<QToolButton>(bench.panel, u"batch_header"_s).click();
        QVERIFY(names.isVisible());
        QCOMPARE(names.toPlainText(), u"design-perspective.png"_s);

        bench.studio.name_design(u"ring"_s);
        QCOMPARE(names.toPlainText(), u"ring-perspective.png"_s);
        child<QCheckBox>(bench.panel, u"batch_view_top"_s).click();
        const QString list = u"batch_metals"_s;
        const auto& metals = child<QListWidget>(bench.panel, list);
        tick(metals, u"auto"_s, false);
        tick(metals, u"18k-rose"_s, true);
        tick(metals, u"platinum-950"_s, true);
        QCOMPARE(names.toPlainText(),
                 u"ring-perspective-18k-rose.png\nring-perspective-platinum-950.png\n"
                 "ring-top-18k-rose.png\nring-top-platinum-950.png"_s);
        const QString counter = u"batch_count"_s;
        const auto& count = child<QLabel>(bench.panel, counter);
        QVERIFY2(count.text().startsWith(u"4 pictures"_s), qPrintable(count.text()));
        const BatchSettings kept = kept_batch_settings();
        QVERIFY(
            (kept.views == std::vector{core::StandardView::Perspective, core::StandardView::Top}));
        QVERIFY((kept.metals == std::vector<std::optional<core::Alloy>>{core::Alloy::Gold18kRose,
                                                                        core::Alloy::Platinum950}));

        auto& kind = child<QComboBox>(bench.panel, u"batch_kind"_s);
        kind.setCurrentIndex(1);
        QVERIFY(!metals.isVisible());
        child<QSpinBox>(bench.panel, u"batch_frames"_s).setValue(3);
        QCOMPARE(names.toPlainText(),
                 u"ring-turntable-001.png\nring-turntable-002.png\nring-turntable-003.png"_s);

        // With no view there is nothing to make.
        kind.setCurrentIndex(0);
        child<QCheckBox>(bench.panel, u"batch_view_top"_s).click();
        child<QCheckBox>(bench.panel, u"batch_view_perspective"_s).click();
        QCOMPARE(names.toPlainText(), QString());
        QCOMPARE(count.text(), u"Choose a view and a metal"_s);
    }

    /// It asks for the command that makes the batch, and for `replace` only
    /// once the user has said so.
    void the_batch_asks_before_it_writes_over_files() {
        Bench bench;
        child<QToolButton>(bench.panel, u"batch_header"_s).click();
        const QSignalSpy asked(&bench.panel, &RenderPanel::command_asked);
        QPushButton& start = bench.button(u"batch_start"_s);
        QVERIFY(!start.isEnabled());  // There is no folder yet.
        const QTemporaryDir folder;
        QVERIFY(answer_file(folder.path(), [&bench] { bench.button(u"batch_choose"_s).click(); }));
        QCOMPARE(QDir(kept_batch_settings().folder), QDir(folder.path()));
        QVERIFY(start.isEnabled());
        start.click();
        QCOMPARE(asked.size(), 1);
        QCOMPARE(asked.last().first().toString(), u"batch"_s);

        QImage image(4, 4, QImage::Format_RGB888);
        image.fill(Qt::red);
        QVERIFY(image.save(folder.filePath(u"design-perspective.png"_s)));
        const auto press = [&start] { start.click(); };
        QVERIFY(answer_question(u"batch_replace"_s, QMessageBox::Cancel, press));
        QCOMPARE(asked.size(), 1);
        QVERIFY(answer_question(u"batch_replace"_s, QMessageBox::Yes, press));
        QCOMPARE(asked.size(), 2);
        QCOMPARE(asked.last().first().toString(), u"batch replace"_s);
        // While a job runs, another design may open under the question.
        QVERIFY(start_endless_job(bench.document));
        QVERIFY(!opens_a_dialog(press));
        QCOMPARE(asked.size(), 2);
        bench.document.jobs().cancel();
        QVERIFY(wait_for_job(bench.document));
        child<QComboBox>(bench.panel, u"batch_kind"_s).setCurrentIndex(1);
        start.click();
        QCOMPARE(asked.last().first().toString(), u"turntable"_s);
    }

    void the_status_counts_the_pictures_of_a_batch() {
        const Variable pause(kBehaviour, "pause");
        const QTemporaryDir folder;
        BatchSettings kept = kept_batch_settings();
        kept.folder = folder.path();
        keep_batch_settings(kept);
        Bench bench;
        add_cube(bench.document);
        QVERIFY(bench.button(u"batch_start"_s).isEnabled());
        StudioSettings settings = kept_studio_settings();
        QVERIFY(take_word(settings, u"48x32"_s).has_value());
        QVERIFY(bench.studio.render_batch(
            settings,
            {.kind = BatchKind::Turntable, .settings = {.frames = 3, .folder = folder.path()}}));
        QVERIFY(!bench.button(u"batch_start"_s).isEnabled());
        QVERIFY(QTest::qWaitFor([&bench] { return bench.status() == u"1 of 3 pictures done"_s; },
                                kPatience));
        bench.studio.stop();
        QVERIFY(wait_for(bench.studio, Phase::Idle));
        QVERIFY2(bench.status().startsWith(u"Stopped: 1 of 3 pictures"_s),
                 qPrintable(bench.status()));
    }

    // The command -----------------------------------------------------------

    /// Its words, in any order, over the settings kept, which stay.
    void render_reads_its_words() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        StudioSettings asked = default_studio_settings();
        QString file;
        int times = 0;
        connect(&panel, &CommandPanel::render_requested, &panel,
                [&](const StudioSettings& settings, const QString& path) {
                    asked = settings;
                    file = path;
                    ++times;
                });
        StudioSettings kept = default_studio_settings();
        QVERIFY(take_word(kept, u"satin"_s).has_value());
        QVERIFY(take_word(kept, u"final"_s).has_value());
        keep_studio_settings(kept);

        type_line(panel, u"render"_s);
        QCOMPARE(times, 1);
        QCOMPARE(file, QString());
        for (const StudioChoice choice : kStudioChoices) {
            QCOMPARE(studio_word(asked, choice), studio_word(kept, choice));
        }

        type_line(panel,
                  u"render \"my ring.png\" top Draft 640x480 18k-white transparent dark-studio "
                  "polished"_s);
        QCOMPARE(times, 2);
        QCOMPARE(file, u"my ring.png"_s);
        const QStringList words{u"top"_s,         u"640x480"_s,  u"draft"_s,    u"dark-studio"_s,
                                u"transparent"_s, u"polished"_s, u"18k-white"_s};
        for (qsizetype index = 0; index < words.size(); ++index) {
            QCOMPARE(studio_word(asked, kStudioChoices.at(static_cast<std::size_t>(index))),
                     words.at(index));
        }
        QCOMPARE(studio_word(kept_studio_settings(), StudioChoice::Quality), u"final"_s);
    }

    /// Views and metals typed take the place of those kept, and the rest is
    /// as kept, the metal of plain solids too.
    void a_batch_reads_its_words() {
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        StudioSettings asked = default_studio_settings();
        BatchOrder order;
        int times = 0;
        connect(&panel, &CommandPanel::batch_requested, &panel,
                [&](const StudioSettings& settings, const BatchOrder& wanted) {
                    asked = settings;
                    order = wanted;
                    ++times;
                });
        keep_batch_settings({.views = {core::StandardView::Right},
                             .metals = {core::Alloy::Gold24k},
                             .frames = 12,
                             .folder = u"/kept"_s});
        StudioSettings kept = default_studio_settings();
        QVERIFY(take_word(kept, u"18k-rose"_s).has_value());
        keep_studio_settings(kept);

        type_line(panel, u"batch"_s);
        QCOMPARE(times, 1);
        QVERIFY(order.kind == BatchKind::Views);
        QVERIFY(order.settings.views == std::vector{core::StandardView::Right});
        QCOMPARE(order.settings.folder, u"/kept"_s);
        QVERIFY(!order.replace);

        type_line(panel, u"batch top 18k-white draft Front auto \"C:/my rings\" replace"_s);
        QCOMPARE(times, 2);
        QVERIFY((order.settings.views ==
                 std::vector{core::StandardView::Top, core::StandardView::Front}));
        QVERIFY((order.settings.metals ==
                 std::vector<std::optional<core::Alloy>>{core::Alloy::Gold18kWhite, std::nullopt}));
        QCOMPARE(order.settings.folder, u"C:/my rings"_s);
        QVERIFY(order.replace);
        QCOMPARE(studio_word(asked, StudioChoice::Quality), u"draft"_s);
        QCOMPARE(studio_word(asked, StudioChoice::Metal), u"18k-rose"_s);
        QCOMPARE(kept_batch_settings().folder, u"/kept"_s);

        type_line(panel, u"turntable 24 front 18k-white ./pictures"_s);
        QCOMPARE(times, 3);
        QVERIFY(order.kind == BatchKind::Turntable);
        QCOMPARE(order.settings.frames, std::size_t{24});
        QCOMPARE(order.settings.folder, u"./pictures"_s);
        QCOMPARE(studio_word(asked, StudioChoice::View), u"front"_s);
        QCOMPARE(studio_word(asked, StudioChoice::Metal), u"18k-white"_s);
    }

    void render_marks_the_word_it_refuses_data() {
        QTest::addColumn<QString>("line");
        QTest::addColumn<qsizetype>("column");
        QTest::addColumn<QString>("reason");
        QTest::newRow("unknown") << u"render draft shiny"_s << qsizetype{13}
                                 << u"'shiny' is nothing a render can be told"_s;
        QTest::newRow("two qualities") << u"render draft top good"_s << qsizetype{17}
                                       << u"'good' says again what another word did"_s;
        QTest::newRow("two files") << u"render a.png b.png"_s << qsizetype{13}
                                   << u"'b.png' says again what another word did"_s;
        QTest::newRow("a view twice") << u"batch top front top"_s << qsizetype{16}
                                      << u"'top' says again what another word did"_s;
        QTest::newRow("two folders")
            << u"batch a/ b/"_s << qsizetype{9} << u"'b/' says again what another word did"_s;
        QTest::newRow("replace twice") << u"batch replace replace"_s << qsizetype{14}
                                       << u"'replace' says again what another word did"_s;
        QTest::newRow("a batch of a number")
            << u"batch 24"_s << qsizetype{6} << u"'24' is nothing a render can be told"_s;
        QTest::newRow("two views of a turntable") << u"turntable top front"_s << qsizetype{14}
                                                  << u"'front' says again what another word did"_s;
        QTest::newRow("two numbers")
            << u"turntable 24 36"_s << qsizetype{13} << u"'36' says again what another word did"_s;
        QTest::newRow("one frame") << u"turntable 1"_s << qsizetype{10}
                                   << u"A turntable has from 2 to 360 pictures, not 1"_s;
        QTest::newRow("too many frames") << u"turntable 361"_s << qsizetype{10}
                                         << u"A turntable has from 2 to 360 pictures, not 361"_s;
    }

    void render_marks_the_word_it_refuses() {
        QFETCH(const QString, line);
        QFETCH(const qsizetype, column);
        QFETCH(const QString, reason);
        DocumentController document;
        ViewportGrid grid;
        const CommandPanel panel(document, grid);
        const QSignalSpy asked(&panel, &CommandPanel::render_requested);
        const QSignalSpy batches(&panel, &CommandPanel::batch_requested);
        type_line(panel, line);
        QCOMPARE(asked.size(), 0);
        QCOMPARE(batches.size(), 0);
        const QStringList log =
            child<QPlainTextEdit>(panel, u"command_log"_s).toPlainText().split(u'\n');
        QCOMPARE(log.at(log.size() - 2), QString(column + 2, u' ') + u'^');
        QVERIFY2(log.last().startsWith(reason), qPrintable(log.last()));
    }

    // The window ------------------------------------------------------------

    /// From an empty window to a picture in a file, typed (#174), and then
    /// from the button, which first ends a command that waits for a point,
    /// as every ribbon button does: left waiting, it would take the views'
    /// clicks while the document renders.
    void a_window_renders_what_it_shows() {
        DocumentController document;
        MainWindow window(document);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto* found = window.findChild<CommandPanel*>();
        QVERIFY(found != nullptr);
        const CommandPanel& panel = *found;
        // A closed dock is no child of the window's. The View menu opens it, with
        // its panel, before anything is rendered.
        QVERIFY(window.findChild<DockWidget*>(u"render"_s) == nullptr);
        auto& toggle = menu_action(child<QMenu>(window, u"view"_s), u"show_render"_s);
        QVERIFY(!toggle.isChecked());
        toggle.trigger();
        QVERIFY(toggle.isChecked());
        QVERIFY(child<QToolButton>(window, u"render_start"_s).isVisible());
        QVERIFY(!child<DockWidget>(window, u"render"_s).isFloating());
        toggle.trigger();
        QVERIFY(!toggle.isChecked());
        QVERIFY(window.findChild<DockWidget*>(u"render"_s) == nullptr);

        type_line(panel, u"ring shank us 7 flat 4 1.6"_s);
        const QTemporaryDir folder;
        const QString path = folder.filePath(u"my ring.png"_s);
        type_line(panel, u"render draft 48x32 \"%1\""_s.arg(path));
        QVERIFY(document.busy());
        auto& dock = child<DockWidget>(window, u"render"_s);
        QVERIFY(dock.isOpen());
        QVERIFY(dock.isVisible());
        QVERIFY(!dock.isFloating());
        RenderStudio& studio = window.render_studio();
        QVERIFY(wait_for(studio, Phase::Idle));
        QCOMPARE(QImage(path).size(), QSize(48, 32));
        QCOMPARE(last_logged(panel), u"Saved %1"_s.arg(QDir::toNativeSeparators(path)));

        StudioSettings small = kept_studio_settings();
        QVERIFY(take_word(small, u"64x64"_s).has_value());
        keep_studio_settings(small);
        type_line(panel, u"gem round 1.5"_s);
        QVERIFY(panel.waiting());
        child<QToolButton>(dock, u"render_start"_s).click();
        QVERIFY(!panel.waiting());
        QVERIFY(studio.phase() == Phase::Preparing);
        QVERIFY(wait_for(studio, Phase::Idle));
        QCOMPARE(studio.picture().size(), QSize(64, 64));

        // A batch, typed and then from the dock, under the design's name.
        QVERIFY(window.save_to(folder.filePath(u"signet.lilivy"_s)));
        QVERIFY(QDir(folder.path()).mkpath(u"typed"_s));
        type_line(panel, u"batch top front 18k-white draft \"%1/typed\""_s.arg(folder.path()));
        QVERIFY(wait_for(studio, Phase::Idle));
        QCOMPARE(QDir(folder.filePath(u"typed"_s)).entryList(QDir::Files),
                 (QStringList{u"signet-front-18k-white.png"_s, u"signet-top-18k-white.png"_s}));
        QVERIFY(answer_file(folder.path(),
                            [&dock] { child<QPushButton>(dock, u"batch_choose"_s).click(); }));
        child<QToolButton>(dock, u"batch_header"_s).click();
        child<QPushButton>(dock, u"batch_start"_s).click();
        QVERIFY(studio.phase() == Phase::Preparing);
        QVERIFY(wait_for(studio, Phase::Idle));
        QVERIFY(QFileInfo::exists(folder.filePath(u"signet-perspective.png"_s)));

        // The View menu closes it, as every dock.
        QVERIFY(toggle.isChecked());
        toggle.trigger();
        QVERIFY(!dock.isOpen());

        // Closed in the middle of a render, it asks first. The design is
        // saved as far as it knows, so nothing else would.
        document.mark_clean();
        const Variable stall(kBehaviour, "stall");
        type_line(panel, u"render"_s);
        QVERIFY(wait_for(studio, Phase::Rendering));
        QVERIFY(answer_render_running(QMessageBox::Cancel, window));
        QVERIFY(window.isVisible());
        QVERIFY(studio.phase() == Phase::Rendering);
        QVERIFY(answer_render_running(QMessageBox::Close, window));
        QVERIFY(!window.isVisible());
    }
};

}  // namespace

std::unique_ptr<QObject> make_render_panel_tests() { return std::make_unique<RenderPanelTest>(); }

}  // namespace lilivy::ui::test

#include "render_panel_test.moc"
