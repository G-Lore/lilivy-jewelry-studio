// SPDX-License-Identifier: GPL-3.0-or-later
// Rendering the open document, with the stand-in for Blender
// (fake_blender.cpp).
#include "lilivy/ui/render_studio.hpp"

#include <QByteArray>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QtEnvironmentVariables>

#include <array>
#include <chrono>
#include <cstddef>
#include <expected>
#include <span>
#include <thread>
#include <utility>

#include "environment.hpp"
#include "fake_blender.hpp"
#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/blender.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "lilivy/ui/viewport.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"
#include "wait_for_job.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;
using Phase = RenderStudio::Phase;

constexpr auto kBehaviour = "LILIVY_FAKE_BLENDER";
constexpr auto kBlenderVariable = "LILIVY_BLENDER";
constexpr core::Millimetres kDeflection{0.1};
/// How long to wait for a render, in milliseconds: no test asserts how long
/// one took.
constexpr int kPatience = 300'000;

QString fake_blender() { return QString::fromUtf8(LILIVY_FAKE_BLENDER_PATH); }

QByteArray content(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void write(const QString& path, const QByteArray& text) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size()) {
        qFatal("Cannot write a file");
    }
}

/// Small enough that the stand-in makes it at once, in eight batches.
StudioSettings small_settings() {
    StudioSettings settings = default_studio_settings();
    if (!take_word(settings, u"48x32"_s) || !take_word(settings, u"good"_s)) {
        qFatal("The settings of the tests are none");
    }
    return settings;
}

/// A studio on a document of its own, and all it has told.
struct Bench {
    DocumentController document;
    ViewportGrid grid;
    RenderStudio studio{document, grid};
    QSignalSpy told{&studio, &RenderStudio::told};
    QSignalSpy missing{&studio, &RenderStudio::blender_missing};
    QSignalSpy previews{&studio, &RenderStudio::previewed};

    void add_cube(core::BodyRole role = core::Plain{}) {
        constexpr core::Millimetres kSide{1.0};
        const auto box = geometry::make_box(kSide, kSide, kSide);
        auto add = geometry::Edit::add_object("Box", document.document().layers().current(),
                                              box.value(), kDeflection, role);
        if (!document.push(std::move(add).value())) {
            qFatal("Cannot add a cube");
        }
    }
    void add_ruby() {
        const auto gem = core::Gem::make(core::Cut::RoundBrilliant,
                                         core::GemSize::diameter(core::Millimetres{2.0}).value(),
                                         core::GemMaterial::Ruby, core::Frame::world());
        auto add = geometry::Edit::add_gem("Ruby", document.document().layers().current(),
                                           gem.value(), kDeflection);
        if (!document.push(std::move(add).value())) {
            qFatal("Cannot add a gem");
        }
    }
    [[nodiscard]] std::size_t objects() const {
        return document.document().model().objects().size();
    }
    [[nodiscard]] QString last_told() const {
        return told.isEmpty() ? QString() : told.last().first().toString();
    }
    bool wait_for(Phase phase) {
        return QTest::qWaitFor([this, phase] { return studio.phase() == phase; }, kPatience);
    }
    bool wait_for_preview() {
        return QTest::qWaitFor([this] { return !previews.isEmpty(); }, kPatience);
    }
    /// Renders to the end; whether there is a picture.
    bool render(const StudioSettings& settings) {
        return studio.render(settings) && wait_for(Phase::Idle) && last_told() == u"Rendered"_s;
    }
    /// The scene.json of the last picture's scene, which the stand-in leaves
    /// in the `.blend` file.
    QJsonObject scene() {
        const QTemporaryDir folder;
        const QString path = folder.filePath(u"scene.blend"_s);
        if (!studio.save_as(path) || !wait_for(Phase::Idle)) {
            return {};
        }
        return QJsonDocument::fromJson(content(path)).object();
    }
};

class RenderStudioTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() {
        QSettings settings;
        settings.clear();
        settings.setValue(kBlenderSetting, fake_blender());
    }
    void cleanup() { QSettings{}.clear(); }

    // Rendering -------------------------------------------------------------

    void a_document_is_rendered() {
        Bench bench;
        bench.add_cube(core::Metal{core::Alloy::Platinum950});
        bench.add_ruby();
        bench.add_cube();
        QVERIFY(bench.studio.picture().isNull());
        QVERIFY(bench.studio.render(small_settings()));
        QVERIFY(bench.studio.phase() == Phase::Preparing);
        QCOMPARE(bench.last_told(),
                 u"Rendering 3 objects; 1 with no metal of its own, shown in Platinum 950"_s);
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.last_told(), u"Rendered"_s);
        QCOMPARE(bench.studio.picture().size(), QSize(48, 32));
        QCOMPARE(qGray(bench.studio.picture().pixel(0, 0)), 255);  // Every sample is in it.
        QVERIFY(bench.studio.blender().has_value());
        QCOMPARE(bench.studio.blender()->path, fake_blender());

        const QJsonArray objects = bench.scene()[u"objects"_s].toArray();
        QCOMPARE(objects.size(), 3);
    }

    /// The document is the user's again as soon as Blender has the scene: it
    /// takes an edit, an undo and even a job while the render runs.
    void the_document_takes_an_edit_while_a_render_runs() {
        const Variable stall(kBehaviour, "stall");
        Bench bench;
        bench.add_cube();
        QVERIFY(bench.studio.render(small_settings()));
        QVERIFY(bench.document.busy());  // While the scene is written.
        QVERIFY(bench.wait_for_preview());
        QVERIFY(bench.studio.phase() == Phase::Rendering);
        QVERIFY(!bench.document.busy());
        bench.add_cube();
        QCOMPARE(bench.objects(), 2U);
        bench.document.undo();
        QCOMPARE(bench.objects(), 1U);
        QVERIFY(bench.studio.phase() == Phase::Rendering);
        // One picture at a time.
        QVERIFY(!bench.studio.render(small_settings()));
        QCOMPARE(bench.last_told(), u"A render is running already: wait for it, or stop it"_s);
        bench.studio.stop();
        QVERIFY(bench.wait_for(Phase::Idle));
    }

    void what_is_edited_meanwhile_is_not_in_the_picture() {
        Bench bench;
        bench.add_cube();
        QVERIFY(bench.studio.render(small_settings()));
        QVERIFY(wait_for_job(bench.document));
        bench.add_cube();
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.scene()[u"objects"_s].toArray().size(), 1);
        QVERIFY(bench.render(small_settings()));
        QCOMPARE(bench.scene()[u"objects"_s].toArray().size(), 2);
    }

    void what_cannot_be_rendered_is_refused() {
        Bench bench;
        QVERIFY(!bench.studio.render(small_settings()));
        QCOMPARE(bench.last_told(), u"Nothing to render: the document is empty"_s);
        QVERIFY(bench.studio.phase() == Phase::Idle);
        QVERIFY(!bench.document.busy());
    }

    void the_picture_is_taken_with_the_camera_of_its_view() {
        Bench bench;
        bench.add_cube();
        StudioSettings settings = small_settings();
        settings.view = core::StandardView::Top;
        QVERIFY(bench.render(settings));
        const QJsonValue top = bench.scene()[u"shots"_s].toArray().first();
        settings.view = core::StandardView::Perspective;
        QVERIFY(bench.render(settings));
        const QJsonValue perspective = bench.scene()[u"shots"_s].toArray().first();
        QVERIFY(top != perspective);
        // With the fit a view that is hidden, as these are, has still to make.
        const geometry::Object& cube = bench.document.document().model().objects().front();
        const std::array shown{SceneItem{.id = cube.id,
                                         .revision = 0,
                                         .mesh = cube.mesh,
                                         .edges = cube.edges,
                                         .colour = QColor(Qt::yellow)}};
        bench.grid.set_scene(shown);
        bench.grid.zoom_extents();
        QVERIFY(bench.render(settings));
        QVERIFY(bench.scene()[u"shots"_s].toArray().first() != perspective);
    }

    // Ending ----------------------------------------------------------------

    void a_stop_keeps_the_picture_so_far() {
        const Variable stall(kBehaviour, "stall");
        Bench bench;
        bench.add_cube();
        const QTemporaryDir folder;
        const QString path = folder.filePath(u"ring.png"_s);
        QVERIFY(bench.studio.render(small_settings(), path));
        QVERIFY(bench.wait_for_preview());
        bench.studio.stop();
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.last_told(),
                 u"Stopped: the picture so far is kept, and ring.png not written"_s);
        QVERIFY(!QFileInfo::exists(path));
        const QImage& picture = bench.studio.picture();
        QCOMPARE(picture.size(), QSize(48, 32));
        QVERIFY(qGray(picture.pixel(0, 0)) < 255);
        // It can be saved all the same.
        QVERIFY(bench.studio.save_as(path));
        QCOMPARE(QImage(path).size(), QSize(48, 32));
    }

    void a_stop_before_there_is_a_picture_keeps_the_last_one() {
        Bench bench;
        bench.add_cube();
        QVERIFY(bench.render(small_settings()));
        const QImage before = bench.studio.picture();
        const Variable blind(kBehaviour, "blind");
        const QSignalSpy progress(&bench.studio, &RenderStudio::progressed);
        QVERIFY(bench.studio.render(small_settings()));
        QVERIFY(QTest::qWaitFor([&progress] { return !progress.isEmpty(); }, kPatience));
        bench.studio.stop();
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.last_told(), u"Stopped before there was a picture"_s);
        QCOMPARE(bench.studio.picture(), before);
    }

    /// While the scene is made it is the job that ends, and the runner tells.
    void a_stop_while_the_scene_is_made_cancels_the_job() {
        Bench bench;
        bench.add_cube();
        const QSignalSpy failures(&bench.document.jobs(), &GeometryJobs::failed);
        QVERIFY(bench.studio.render(small_settings()));
        bench.studio.stop();
        QVERIFY(bench.wait_for(Phase::Idle));
        QVERIFY(!bench.document.busy());
        QCOMPARE(failures.size(), 1);
        QVERIFY(bench.studio.picture().isNull());
        QVERIFY(bench.render(small_settings()));  // And the next one runs.
    }

    void a_render_that_fails_keeps_the_last_picture() {
        Bench bench;
        bench.add_cube();
        QVERIFY(bench.render(small_settings()));
        const QImage before = bench.studio.picture();
        {
            const Variable crash(kBehaviour, "crash");
            StudioSettings larger = small_settings();
            QVERIFY(take_word(larger, u"64x64"_s).has_value());
            QVERIFY(bench.studio.render(larger));
            QVERIFY(bench.wait_for(Phase::Idle));
        }
        QCOMPARE(bench.last_told(), u"Not rendered: Blender ended unexpectedly"_s);
        QCOMPARE(bench.studio.picture(), before);
        const QTemporaryDir folder;
        const QString path = folder.filePath(u"ring.png"_s);
        QVERIFY(bench.studio.save_as(path));
        QCOMPARE(QImage(path).size(), before.size());
        // The scene that goes with it, too.
        QCOMPARE(bench.scene()[u"shots"_s].toArray().first()[u"width"_s].toInt(), 48);
    }

    // Files -----------------------------------------------------------------

    void a_file_typed_with_it_gets_the_picture() {
        Bench bench;
        bench.add_cube();
        const QTemporaryDir folder;
        const QString path = folder.filePath(u"añillo 宝石.png"_s);
        QVERIFY(bench.studio.render(small_settings(), path));
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.last_told(), u"Saved %1"_s.arg(QDir::toNativeSeparators(path)));
        QCOMPARE(QImage(path).size(), QSize(48, 32));
        QCOMPARE(
            QDir(folder.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
            QStringList{u"añillo 宝石.png"_s});
    }

    void a_file_that_cannot_be_the_pictures_is_refused_before_it_is_made() {
        Bench bench;
        bench.add_cube();
        const QTemporaryDir folder;
        const QString there = folder.filePath(u"there.png"_s);
        write(there, "mine");
        QVERIFY(!bench.studio.render(small_settings(), there));
        QVERIFY2(bench.last_told().contains(u"is there already"_s), qPrintable(bench.last_told()));
        QVERIFY(!bench.studio.render(small_settings(), folder.filePath(u"no/ring.png"_s)));
        QVERIFY2(bench.last_told().startsWith(u"There is no folder"_s),
                 qPrintable(bench.last_told()));
        QVERIFY(!bench.studio.render(small_settings(), folder.filePath(u"ring.jpg"_s)));
        QCOMPARE(bench.last_told(), u"ring.jpg: a picture is a .png file"_s);
#ifdef Q_OS_LINUX
        // A folder that takes no file, not even root's.
        QVERIFY(!bench.studio.render(small_settings(), u"/proc/ring.png"_s));
        QCOMPARE(bench.last_told(), u"No file can be written in /proc"_s);
#endif
        QVERIFY(bench.studio.phase() == Phase::Idle);
        QCOMPARE(content(there), "mine"_ba);
    }

    /// What came to have the name while Blender rendered is not written over.
    void a_file_that_appears_meanwhile_is_kept() {
        Bench bench;
        bench.add_cube();
        const QTemporaryDir folder;
        const QString path = folder.filePath(u"ring.png"_s);
        QVERIFY(bench.studio.render(small_settings(), path));
        write(path, "mine");
        QVERIFY(bench.wait_for(Phase::Idle));
        QVERIFY2(bench.last_told().startsWith(u"Rendered, and not saved"_s),
                 qPrintable(bench.last_told()));
        QCOMPARE(content(path), "mine"_ba);
        QVERIFY(!bench.studio.picture().isNull());
    }

    void the_picture_and_its_scene_are_saved() {
        Bench bench;
        const QTemporaryDir folder;
        const QString picture = folder.filePath(u"ring.png"_s);
        const QString scene = folder.filePath(u"ring.blend"_s);
        QVERIFY(!bench.studio.save_as(picture));
        QCOMPARE(bench.last_told(), u"There is no picture to save yet"_s);
        bench.add_cube();
        QVERIFY(bench.render(small_settings()));

        write(picture, "old");
        write(scene, "old");
        QVERIFY(bench.studio.save_as(picture));
        QCOMPARE(QImage(picture), bench.studio.picture());
        QVERIFY(bench.studio.save_as(scene));
        QVERIFY(bench.studio.phase() == Phase::Saving);
        QVERIFY(!bench.studio.save_as(picture));  // One thing at a time.
        QCOMPARE(bench.last_told(), u"Blender is saving a scene: wait for it, or stop it"_s);
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.last_told(), u"Saved %1"_s.arg(QDir::toNativeSeparators(scene)));
        QVERIFY(content(scene).startsWith('{'));
        QVERIFY(!bench.studio.save_as(folder.filePath(u"ring.jpg"_s)));
        QCOMPARE(bench.last_told(),
                 u"ring.jpg: a picture is saved as .png, and its scene as .blend"_s);
        QCOMPARE(
            QDir(folder.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
            (QStringList{u"ring.blend"_s, u"ring.png"_s}));
    }

    /// A folder has the name, which no file replaces: the way to a failed
    /// replacement that needs no permissions, which root on Linux ignores.
    void a_save_that_fails_leaves_the_old_file() {
        Bench bench;
        bench.add_cube();
        QVERIFY(bench.render(small_settings()));
        const QTemporaryDir folder;
        for (const QString& name : {u"ring.png"_s, u"ring.blend"_s}) {
            const QString taken = folder.filePath(name);
            QVERIFY(QDir().mkpath(taken));
            write(taken + u"/inside"_s, "mine");
            bench.studio.save_as(taken);
            QVERIFY(bench.wait_for(Phase::Idle));
            QVERIFY2(bench.last_told().endsWith(u"the file cannot be replaced"_s),
                     qPrintable(bench.last_told()));
            QCOMPARE(content(taken + u"/inside"_s), "mine"_ba);
        }
        // Blender failing to make the scene leaves the old one too.
        const QString old = folder.filePath(u"old.blend"_s);
        write(old, "old");
        const Variable error(kBehaviour, "error");
        QVERIFY(bench.studio.save_as(old));
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.last_told(),
                 u"old.blend is not saved: Blender could not render: Error: no space left"_s);
        QCOMPARE(content(old), "old"_ba);
        QCOMPARE(
            QDir(folder.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
            (QStringList{u"old.blend"_s, u"ring.blend"_s, u"ring.png"_s}));
    }

    /// The picture is the studio's: a busy document does not keep it.
    void a_picture_is_saved_while_a_job_runs() {
        Bench bench;
        bench.add_cube();
        QVERIFY(bench.render(small_settings()));
        QVERIFY(bench.document.jobs().start(
            u"Union"_s, {},
            [](std::span<const JobInput> /*inputs*/, const geometry::Interrupt& interrupt)
                -> std::expected<Landing, geometry::GeometryError> {
                while (!interrupt.stopped()) {
                    std::this_thread::sleep_for(std::chrono::milliseconds{1});
                }
                return std::unexpected(geometry::GeometryError{
                    .kind = geometry::GeometryErrorKind::Cancelled, .message = "cancelled"});
            }));
        const QTemporaryDir folder;
        QVERIFY(bench.studio.save_as(folder.filePath(u"ring.png"_s)));
        QVERIFY(!bench.studio.render(small_settings()));
        QCOMPARE(bench.last_told(), busy_refusal(u"Union"_s));
        QVERIFY(!bench.studio.find());
        // The end of a job that is not the studio's is nothing to it.
        const QSignalSpy phases(&bench.studio, &RenderStudio::phase_changed);
        bench.document.jobs().cancel();
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(phases.size(), 0);
    }

    // Blender ---------------------------------------------------------------

    void a_render_without_a_blender_says_so() {
        QSettings{}.setValue(kBlenderSetting, u"/no/such/blender"_s);
        Bench bench;
        bench.add_cube();
        QVERIFY(bench.studio.render(small_settings()));
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.missing.size(), 1);
        QVERIFY(!bench.studio.blender().has_value());
        QVERIFY(bench.studio.picture().isNull());
        QVERIFY(!bench.document.busy());
    }

    void an_old_blender_is_missing_with_its_version() {
        const Variable old(kBehaviour, "old");
        Bench bench;
        QVERIFY(bench.studio.find());
        QVERIFY(bench.studio.phase() == Phase::Checking);
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.missing.size(), 1);
        QVERIFY(bench.missing.first().first().toString().contains(u"4.0.2"_s));
    }

    void a_blender_located_is_the_one_that_renders() {
        QSettings{}.setValue(kBlenderSetting, u"/no/such/blender"_s);
        Bench bench;
        bench.add_cube();
        // One that is none changes nothing.
        QVERIFY(bench.studio.locate(u"/none/here"_s));
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.missing.size(), 0);
        QVERIFY2(bench.last_told().startsWith(u"There is no Blender at"_s),
                 qPrintable(bench.last_told()));
        QCOMPARE(QSettings{}.value(kBlenderSetting).toString(), u"/no/such/blender"_s);

        QVERIFY(bench.studio.locate(fake_blender()));
        QVERIFY(bench.wait_for(Phase::Idle));
        QCOMPARE(bench.last_told(),
                 u"Blender 5.3.1 at %1"_s.arg(QDir::toNativeSeparators(fake_blender())));
        QCOMPARE(QSettings{}.value(kBlenderSetting).toString(), fake_blender());
        QVERIFY(bench.render(small_settings()));
    }

    /// The one that rendered may be gone by then, replaced by a newer one.
    void a_scene_is_saved_with_the_blender_located_since() {
        // Beside the stand-in: on Windows its libraries are there.
        const QFileInfo fake(fake_blender());
        const QString gone = fake.dir().filePath(u"gone-"_s + fake.fileName());
        const auto clean = qScopeGuard([&gone] { QFile::remove(gone); });
        QFile::remove(gone);
        QVERIFY(QFile::copy(fake_blender(), gone));
        QSettings{}.setValue(kBlenderSetting, gone);
        Bench bench;
        bench.add_cube();
        QVERIFY(bench.render(small_settings()));
        QVERIFY(QFile::remove(gone));
        QVERIFY(bench.studio.locate(fake_blender()));
        QVERIFY(bench.wait_for(Phase::Idle));
        QVERIFY(!bench.scene().isEmpty());
    }

    /// A Blender that fails may be gone: the next render looks again.
    void a_blender_is_looked_for_again_after_a_failure() {
        Bench bench;
        bench.add_cube();
        {
            const Variable crash(kBehaviour, "crash");
            QVERIFY(bench.studio.render(small_settings()));
            QVERIFY(bench.wait_for(Phase::Idle));
        }
        QVERIFY(!bench.studio.blender().has_value());
        QVERIFY(bench.render(small_settings()));
        QVERIFY(bench.studio.blender().has_value());
    }

    /// The scenes' folders go with the studio, and with the picture replaced.
    void nothing_is_left_in_the_temporary_folder() {
        const QTemporaryDir temporary;
        const Variable folder("TMPDIR", temporary.path().toLocal8Bit());
        const Variable tmp("TMP", QDir::toNativeSeparators(temporary.path()).toLocal8Bit());
        const auto scenes = [&temporary] {
            return QDir(temporary.path()).entryList({u"lilivy-render-*"_s}, QDir::Dirs).size();
        };
        {
            Bench bench;
            bench.add_cube();
            QVERIFY(bench.render(small_settings()));
            QCOMPARE(scenes(), 1);
            QVERIFY(bench.render(small_settings()));
            QCOMPARE(scenes(), 1);
            const Variable stall(kBehaviour, "stall");
            QVERIFY(bench.studio.render(small_settings()));
            QVERIFY(bench.wait_for_preview());
            // It goes in the middle of a render.
        }
        QCOMPARE(scenes(), 0);
    }

    // The real one ----------------------------------------------------------

    /// Not a gate: it runs where LILIVY_BLENDER names a Blender, before the
    /// pull request that changes what it covers (CONTRIBUTING.md).
    void the_real_blender_renders_a_document() {
        if (qEnvironmentVariableIsEmpty(kBlenderVariable)) {
            QSKIP("LILIVY_BLENDER is not set: the real Blender was not run");
        }
        QSettings{}.remove(kBlenderSetting);
        Bench bench;
        bench.add_cube();
        bench.add_ruby();
        const QTemporaryDir folder;
        StudioSettings settings = small_settings();
        QVERIFY(take_word(settings, u"240x160"_s).has_value());
        QVERIFY(bench.studio.render(settings, folder.filePath(u"ring.png"_s)));
        QVERIFY(bench.wait_for(Phase::Idle));
        QVERIFY2(bench.last_told().startsWith(u"Saved "_s), qPrintable(bench.last_told()));
        const QImage picture(folder.filePath(u"ring.png"_s));
        QCOMPARE(picture.size(), QSize(240, 160));
        QVERIFY(picture.pixel(120, 80) != picture.pixel(0, 0));
        QVERIFY(bench.studio.save_as(folder.filePath(u"ring.blend"_s)));
        QVERIFY(bench.wait_for(Phase::Idle));
        QVERIFY2(bench.last_told().startsWith(u"Saved "_s), qPrintable(bench.last_told()));
    }
};

}  // namespace

int run_render_studio_tests(int argc, char** argv) {
    RenderStudioTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "render_studio_test.moc"
