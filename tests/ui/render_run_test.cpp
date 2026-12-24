// SPDX-License-Identifier: GPL-3.0-or-later
// Finding Blender and running it, with the stand-in for it (fake_blender.cpp).
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QImage>
#include <QJsonDocument>
#include <QJsonValue>
#include <QList>
#include <QLockFile>
#include <QObject>
#include <QSettings>
#include <QSignalSpy>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QVariant>
#include <QtEnvironmentVariables>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "../render/scenes.hpp"
#include "environment.hpp"
#include "fake_blender.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/render/progress.hpp"
#include "lilivy/render/scene.hpp"
#include "lilivy/ui/blender.hpp"
#include "lilivy/ui/file_path.hpp"
#include "lilivy/ui/render_run.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

constexpr auto kBehaviour = "LILIVY_FAKE_BLENDER";
constexpr auto kBlenderVariable = "LILIVY_BLENDER";

QString fake_blender() { return QString::fromUtf8(LILIVY_FAKE_BLENDER_PATH); }

/// The name a Blender has in the folder it is installed in.
QString program_name() {
#ifdef Q_OS_WIN
    return u"blender.exe"_s;
#else
    return u"blender"_s;
#endif
}

/// Makes an empty file at `path`, and its folders, that may be run.
void make_program(const QString& path) {
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.close();
    QVERIFY(file.setPermissions(file.permissions() | QFile::ExeOwner | QFile::ExeUser));
}

constexpr int kWidth = 24;
constexpr int kHeight = 16;
/// How many times larger a picture the real Blender is asked for.
constexpr int kRealScale = 8;
/// How long to wait for a render, in milliseconds: no test asserts how long
/// one took.
constexpr int kPatience = 300'000;

constexpr auto kDraft = render::Quality::Draft;
constexpr auto kGood = render::Quality::Good;
constexpr auto kFinal = render::Quality::Final;
/// How many batches of samples a Good picture is.
constexpr int kGoodBatches = 8;

/// A scene of `count` shots, each a little wider than the last, written in a
/// folder whose name has all that a path may, and the stand-in to render it.
struct Scene {
    explicit Scene(render::Quality quality, int count, int scale = 1) {
        std::vector<render::Shot> views;
        for (int shot = 0; shot < count; ++shot) {
            views.push_back(
                render::testing::shot(core::StandardView::Perspective,
                                      static_cast<std::uint32_t>((kWidth + shot) * scale),
                                      static_cast<std::uint32_t>(kHeight * scale)));
        }
        render::Look look = render::testing::kLook;
        look.quality = quality;
        std::vector<render::RenderObject> objects;
        objects.push_back(render::testing::metal());
        objects.push_back(render::testing::gem());
        written = render::RenderScene::make(std::move(objects), std::move(views), look);
        if (!written || !render::write_scene(to_path(folder()), *written, {})) {
            qFatal("The scene could not be written");
        }
    }

    [[nodiscard]] QString folder() const { return home.filePath(u"añó {x} # 100% 宝石"_s); }
    [[nodiscard]] const std::vector<render::Shot>& shots() const { return written->shots(); }

    /// Whether no stand-in renders the scene: the lock it holds is free, or
    /// its owner is no more.
    [[nodiscard]] bool is_free() const {
        QLockFile lock(folder() + u"/fake.lock"_s);
        lock.setStaleLockTime(std::chrono::milliseconds::zero());
        return lock.tryLock(std::chrono::milliseconds::zero());
    }

    /// Lets a stand-in that waits for it go on.
    void go() const {
        QFile file(folder() + u"/go"_s);
        if (!file.open(QIODevice::WriteOnly)) {
            qFatal("The file go could not be made");
        }
    }

    QTemporaryDir home;
    std::expected<render::RenderScene, render::SceneError> written =
        std::unexpected(render::SceneError{});
    Blender blender{.path = fake_blender(), .version = render::kMinimumBlender};
};

/// A run, and all it has told.
struct Watched {
    RenderRun run;
    QSignalSpy fractions{&run, &RenderRun::progressed};
    QSignalSpy previews{&run, &RenderRun::preview};
    QSignalSpy done{&run, &RenderRun::shot_done};
    QSignalSpy lost{&run, &RenderRun::shot_failed};
    QSignalSpy finishes{&run, &RenderRun::finished};
    QSignalSpy failures{&run, &RenderRun::failed};

    bool start(const Scene& scene) {
        return run.start(scene.blender, scene.folder(), scene.shots()).has_value();
    }
    bool wait() {
        return QTest::qWaitFor([this] { return !run.busy(); }, kPatience);
    }
    bool wait_for_preview() {
        return QTest::qWaitFor([this] { return !previews.isEmpty(); }, kPatience);
    }
    bool wait_for_batches(qsizetype count) {
        return QTest::qWaitFor([this, count] { return fractions.size() >= count; }, kPatience);
    }
    /// How it ended: "finished", the reason it failed, or "" for anything
    /// but the one end a render has.
    [[nodiscard]] QString ends() const {
        if (finishes.size() + failures.size() != 1) {
            return {};
        }
        return failures.isEmpty() ? u"finished"_s : failures.first().first().toString();
    }
};

}  // namespace

class RenderRunTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void cleanup() { QSettings{}.remove(kBlenderSetting); }

    // Finding Blender -------------------------------------------------------

    void a_new_enough_blender_is_accepted() {
        const auto blender = check_blender(fake_blender());
        QVERIFY2(blender.has_value(), qPrintable(blender.error_or(QString())));
        QCOMPARE(blender->path, fake_blender());
        QVERIFY((blender->version == render::BlenderVersion{.major = 5, .minor = 3, .patch = 1}));
    }

    void an_old_blender_is_refused_with_both_versions() {
        const Variable behaviour(kBehaviour, "old");
        const auto blender = check_blender(fake_blender());
        QVERIFY(!blender);
        QVERIFY2(blender.error().contains(u"4.0.2"_s), qPrintable(blender.error()));
        QVERIFY2(blender.error().contains(u"5.3 or newer"_s), qPrintable(blender.error()));
    }

    void another_program_is_refused() {
        const Variable behaviour(kBehaviour, "stranger");
        const auto blender = check_blender(fake_blender());
        QVERIFY(!blender);
        QVERIFY2(blender.error().contains(u"is not Blender"_s), qPrintable(blender.error()));
    }

    void a_file_that_is_missing_or_no_program_is_refused() {
        const QTemporaryDir folder;
        const QString path = folder.filePath(u"blender.txt"_s);
        const auto missing = check_blender(path);
        QVERIFY(!missing);
        QVERIFY2(missing.error().startsWith(u"There is no Blender at"_s),
                 qPrintable(missing.error()));

        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        const auto text = check_blender(path);
        QVERIFY(!text);
        QVERIFY2(text.error().contains(u"could not be started"_s), qPrintable(text.error()));
        // A folder is no program either.
        QVERIFY(!check_blender(folder.path()));
    }

    /// Ending Blender's launcher leaves running the Blender it started.
    void the_launcher_stands_for_the_blender_beside_it() {
        const QTemporaryDir folder;
        const QString launcher = folder.filePath(u"Blender-Launcher.exe"_s);
        make_program(launcher);
        const auto alone = check_blender(launcher);
        QVERIFY(!alone);
        QVERIFY2(alone.error().endsWith(program_name()), qPrintable(alone.error()));
    }

#ifdef Q_OS_WIN
    /// Ending a script on Windows leaves running what it started.
    void a_script_is_refused() {
        const QTemporaryDir folder;
        const QString script = folder.filePath(u"blender.bat"_s);
        make_program(script);
        const auto blender = check_blender(script);
        QVERIFY(!blender);
        QVERIFY2(blender.error().contains(u"is a script"_s), qPrintable(blender.error()));
    }
#endif

    /// What was checked is what runs, wherever the current folder is by then.
    void a_path_is_made_whole_and_a_name_looked_for_on_the_path() {
        const QFileInfo fake(fake_blender());
        const auto relative =
            check_blender(u"./"_s + QDir::current().relativeFilePath(fake_blender()));
        QVERIFY2(relative.has_value(), qPrintable(relative.error_or(QString())));
        QVERIFY(QFileInfo(relative->path).isAbsolute());
        QCOMPARE(QFileInfo(relative->path).canonicalFilePath(), fake.canonicalFilePath());

        // A file of that name in the current folder is not the one meant.
        const QTemporaryDir folder;
        QFile decoy(folder.filePath(fake.fileName()));
        QVERIFY(decoy.open(QIODevice::WriteOnly));
        decoy.close();
        const QString here = QDir::currentPath();
        QVERIFY(QDir::setCurrent(folder.path()));
        const Variable path("PATH", fake.absolutePath().toLocal8Bit() +
                                        QDir::listSeparator().toLatin1() + qgetenv("PATH"));
        const auto named = check_blender(fake.completeBaseName());
        QVERIFY(QDir::setCurrent(here));
        QVERIFY2(named.has_value(), qPrintable(named.error_or(QString())));
        QCOMPARE(QFileInfo(named->path).canonicalFilePath(), fake.canonicalFilePath());
    }

    void a_name_that_is_not_on_the_path_is_not_taken_from_the_current_folder() {
        const QTemporaryDir folder;
        const QTemporaryDir empty;
        make_program(folder.filePath(program_name()));
        const QString here = QDir::currentPath();
        QVERIFY(QDir::setCurrent(folder.path()));
        const Variable path("PATH", empty.path().toLocal8Bit());
        const auto blender = check_blender(u"blender-of-mine"_s);
        const auto decoy = check_blender(u"blender"_s);
        QVERIFY(QDir::setCurrent(here));
        QVERIFY(!blender);
        QCOMPARE(blender.error(), u"There is no program called \"blender-of-mine\" on PATH"_s);
#ifndef Q_OS_WIN
        // Windows itself counts the current folder as on PATH.
        QVERIFY(!decoy);
        QCOMPARE(decoy.error(), u"There is no program called \"blender\" on PATH"_s);
#endif
    }

    /// The caller is told to stay off the UI thread, so it has to work on a
    /// thread Qt knows nothing of.
    void a_blender_is_found_on_a_worker_thread() {
        std::expected<Blender, QString> blender = std::unexpected(u"not asked"_s);
        std::jthread([&blender] {
            blender = find_blender(
                {.setting = fake_blender(), .variable = {}, .on_path = {}, .installs = {}});
        }).join();
        QVERIFY2(blender.has_value(), qPrintable(blender.error_or(QString())));
    }

    void what_the_user_chose_is_not_replaced() {
        const QString missing = u"/no/such/blender"_s;
        // The setting comes first, and one that is wrong is reported.
        auto blender = find_blender({.setting = missing,
                                     .variable = fake_blender(),
                                     .on_path = fake_blender(),
                                     .installs = {fake_blender()}});
        QVERIFY(!blender);
        QVERIFY(blender.error().contains(QDir::toNativeSeparators(missing)));
        // Then the variable, likewise.
        blender = find_blender({.setting = {},
                                .variable = missing,
                                .on_path = fake_blender(),
                                .installs = {fake_blender()}});
        QVERIFY(!blender);
        QVERIFY(blender.error().contains(QDir::toNativeSeparators(missing)));
        blender = find_blender(
            {.setting = {}, .variable = fake_blender(), .on_path = missing, .installs = {}});
        QVERIFY(blender.has_value());
    }

    void a_blender_that_will_not_do_does_not_hide_the_next() {
        const QString missing = u"/no/such/blender"_s;
        const auto blender = find_blender({.setting = {},
                                           .variable = {},
                                           .on_path = missing,
                                           .installs = {missing, fake_blender()}});
        QVERIFY(blender.has_value());
        QCOMPARE(blender->path, fake_blender());
    }

    void without_any_that_will_do_the_reason_is_the_first_ones() {
        const auto none =
            find_blender({.setting = {}, .variable = {}, .on_path = {}, .installs = {}});
        QVERIFY(!none);
        QVERIFY2(none.error().contains(u"5.3 or newer"_s), qPrintable(none.error()));

        const Variable behaviour(kBehaviour, "old");
        const auto old = find_blender({.setting = {},
                                       .variable = {},
                                       .on_path = fake_blender(),
                                       .installs = {u"/no/such/blender"_s}});
        QVERIFY(!old);
        QVERIFY2(old.error().contains(u"4.0.2"_s), qPrintable(old.error()));
    }

    void the_places_are_read_from_the_settings_and_the_environment() {
        QSettings{}.setValue(kBlenderSetting, u"/set/blender"_s);
        const Variable variable(kBlenderVariable, "/named/blender");
        const QTemporaryDir folder;
        const QString on_path = folder.filePath(u"bin/"_s + program_name());
        make_program(on_path);
        // Installed folders are taken by number, not by letter; one with no
        // Blender in it is not taken.
#ifdef Q_OS_WIN
        const auto* const home = "ProgramFiles";
        const QString root = folder.filePath(u"Blender Foundation/"_s);
#else
        const auto* const home = "HOME";
        const QString root = folder.filePath(u"opt/"_s);
#endif
        make_program(root + u"Blender 5.9/"_s + program_name());
        make_program(root + u"blender-5.10.1-linux-x64/"_s + program_name());
        make_program(root + u"blender-5.3.1/"_s + program_name());
        QVERIFY(QDir().mkpath(root + u"Blender 6.0"_s));
        const Variable path("PATH", folder.filePath(u"bin"_s).toLocal8Bit());
        const Variable homes(home, folder.path().toLocal8Bit());

        const BlenderPlaces places = blender_places();
        QCOMPARE(places.setting, u"/set/blender"_s);
        QCOMPARE(places.variable, u"/named/blender"_s);
        QCOMPARE(QFileInfo(places.on_path).canonicalFilePath(),
                 QFileInfo(on_path).canonicalFilePath());
        QStringList ours;
        for (const QString& install : places.installs) {
            // Not those of this computer, in /opt.
            if (install.startsWith(folder.path())) {
                ours.append(install.sliced(root.size()).section(u'/', 0, 0));
            }
        }
        QCOMPARE(ours, (QStringList{u"blender-5.10.1-linux-x64"_s, u"Blender 5.9"_s,
                                    u"blender-5.3.1"_s}));
    }

    // Running it ------------------------------------------------------------
    //
    // How many previews come is not certain: on Windows a file that is just
    // being replaced cannot be opened, and that preview is missed. Where one
    // is counted on, the stand-in stays after it (`stall`).

    void a_render_tells_of_every_shot_and_finishes() {
        const Scene scene(kGood, 2);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.run.busy());
        QVERIFY(watched.wait());

        QCOMPARE(watched.ends(), u"finished"_s);
        QCOMPARE(watched.done.size(), 2);
        QVERIFY(watched.previews.size() <= 2 * (kGoodBatches - 1));
        for (int shot = 0; shot < 2; ++shot) {
            QCOMPARE(watched.done.at(shot).at(0).value<std::size_t>(),
                     static_cast<std::size_t>(shot));
            const auto picture = watched.done.at(shot).at(1).value<QImage>();
            QCOMPARE(picture.size(), QSize(kWidth + shot, kHeight));
            QCOMPARE(qRed(picture.pixel(0, 0)), 255);
        }
        QCOMPARE(watched.fractions.size(), 2 * kGoodBatches);
        double last = 0.0;
        for (const QList<QVariant>& told : watched.fractions) {
            QVERIFY(told.at(0).toDouble() > last);
            last = told.at(0).toDouble();
        }
        QCOMPARE(last, 1.0);
        QVERIFY(scene.is_free());
    }

    void one_render_runs_at_a_time_and_another_may_follow() {
        const Scene scene(kDraft, 1);
        const Scene other(kDraft, 1);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(!watched.start(other));
        QVERIFY(watched.wait());
        QCOMPARE(watched.done.size(), 1);
        QVERIFY(watched.start(other));
        QVERIFY(watched.wait());
        QCOMPARE(watched.done.size(), 2);
        QCOMPARE(watched.finishes.size(), 2);
        QCOMPARE(watched.failures.size(), 0);
    }

    void what_cannot_start_is_refused_at_once() {
        const Scene scene(kDraft, 1);
        Watched watched;
        QVERIFY(!watched.run.start(scene.blender, scene.folder(), {}));
        const auto nowhere =
            watched.run.start(scene.blender, scene.folder() + u"/no/such/folder"_s, scene.shots());
        QVERIFY(!nowhere);
        QVERIFY2(nowhere.error().contains(u"cannot be written"_s), qPrintable(nowhere.error()));
        QVERIFY(!watched.run.busy());
        QCOMPARE(watched.failures.size(), 0);
    }

    void a_blender_that_is_gone_fails_once() {
        Scene scene(kDraft, 1);
        scene.blender.path = u"/no/such/blender"_s;
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.run.busy());
        QVERIFY(watched.wait());
        QCOMPARE(watched.failures.size(), 1);
        QVERIFY2(watched.ends().contains(u"could not be started"_s), qPrintable(watched.ends()));
    }

    void every_way_a_render_can_fail_is_told_data() {
        QTest::addColumn<QByteArray>("behaviour");
        QTest::addColumn<QString>("reason");
        QTest::addColumn<int>("shots_done");
        QTest::newRow("a Python error")
            << "error"_ba << u"Blender could not render: Error: no space left"_s << 1;
        QTest::newRow("an exit code") << "broken"_ba << u"Blender ended with exit code 7"_s << 1;
        QTest::newRow("a crash") << "crash"_ba << u"Blender ended unexpectedly"_s << 0;
        QTest::newRow("a shot") << "skip"_ba << u"Blender could not render: Error: no space left"_s
                                << 1;
        QTest::newRow("half a file")
            << "truncated"_ba << u"The picture Blender made cannot be read"_s << 0;
        QTest::newRow("another size")
            << "small"_ba << u"The picture Blender made cannot be read"_s << 0;
        QTest::newRow("a missing picture")
            << "unfinished"_ba << u"Blender ended before every picture was made"_s << 1;
    }

    void every_way_a_render_can_fail_is_told() {
        QFETCH(const QByteArray, behaviour);
        QFETCH(const QString, reason);
        QFETCH(const int, shots_done);
        const Variable variable(kBehaviour, behaviour);
        const Scene scene(kGood, 2);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), reason);
        QCOMPARE(watched.done.size(), shots_done);
        QVERIFY(scene.is_free());
    }

    /// The others are made, and each failure is told as it comes.
    void a_shot_that_fails_does_not_stop_the_rest_data() {
        QTest::addColumn<QByteArray>("behaviour");
        QTest::addColumn<int>("failed");
        QTest::addColumn<int>("done");
        QTest::addColumn<QString>("reason");
        QTest::newRow("Blender says so") << "skip"_ba << 1 << 2 << u"Error: no space left"_s;
        QTest::newRow("their files are no pictures")
            << "truncated"_ba << 3 << 0 << u"The picture Blender made cannot be read"_s;
    }

    void a_shot_that_fails_does_not_stop_the_rest() {
        QFETCH(const QByteArray, behaviour);
        QFETCH(const int, failed);
        QFETCH(const int, done);
        QFETCH(const QString, reason);
        const Variable variable(kBehaviour, behaviour);
        const Scene scene(kGood, 3);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.lost.size(), failed);
        for (int shot = 0; shot < failed; ++shot) {
            QCOMPARE(watched.lost.at(shot).at(0).value<std::size_t>(),
                     static_cast<std::size_t>(shot));
            QCOMPARE(watched.lost.at(shot).at(1).toString(), reason);
        }
        QCOMPARE(watched.done.size(), done);
        for (int shot = 0; shot < done; ++shot) {
            QCOMPARE(watched.done.at(shot).at(0).value<std::size_t>(),
                     static_cast<std::size_t>(failed + shot));
        }
        QVERIFY(watched.ends().endsWith(reason));
    }

    /// It is the picture that matters, and not its place.
    void a_finished_picture_whose_place_never_comes_free_is_no_failure() {
        const Variable variable(kBehaviour, "kept");
        const Scene scene(kGood, 2);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.lost.size(), 0);
        QCOMPARE(watched.done.size(), 2);
        QCOMPARE(watched.ends(), u"finished"_s);
    }

    void a_finished_picture_that_can_never_be_opened_fails_its_shot() {
        const Variable variable(kBehaviour, "lost");
        const Scene scene(kDraft, 1);  // Its first picture is its last.
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.lost.size(), 1);
        QCOMPARE(watched.done.size(), 0);
        QCOMPARE(watched.ends(), u"The picture Blender made cannot be read"_s);
    }

    /// Every picture is there and told of: how Blender quit is its own affair.
    void a_crash_after_the_last_picture_fails_nothing() {
        const Variable variable(kBehaviour, "late");
        const Scene scene(kGood, 2);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
        QCOMPARE(watched.done.size(), 2);
    }

    void a_blender_stuck_after_the_last_picture_fails_nothing() {
        const Variable variable(kBehaviour, "linger");
        const Scene scene(kDraft, 1);
        Watched watched;
        watched.run.set_stall_limit(std::chrono::seconds{5});
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
        QCOMPARE(watched.done.size(), 1);
        QVERIFY(scene.is_free());
    }

    /// The next render of a queue is begun from the last one's end. Here
    /// Blender has ended, with all it printed still unread, before we handle an
    /// event, and a slot handles events besides: then the end comes to us from
    /// inside QProcess's own, which must not take the next render for the one
    /// that ended.
    void a_slot_may_start_the_next_render() {
        // Of the end and the output Qt attends to one first, by the hash of
        // their descriptors, and only the end first is the case meant. A file
        // more held open each time gives them other numbers.
        const QTemporaryDir folder;
        std::vector<std::unique_ptr<QFile>> held;
        for (int time = 0; time < 8; ++time) {
            held.push_back(std::make_unique<QFile>(folder.filePath(QString::number(time))));
            QVERIFY(held.back()->open(QIODevice::WriteOnly));
            const Scene scene(kGood, 1);
            const Scene next(kGood, 2);
            Watched watched;
            bool started = false;
            connect(&watched.run, &RenderRun::shot_done, &watched.run, [&started] {
                if (!started) {
                    QTest::qWait(50);
                }
            });
            connect(&watched.run, &RenderRun::finished, &watched.run, [&] {
                if (!started) {
                    started = watched.start(next);
                }
            });
            QVERIFY(watched.start(scene));
            // No event is handled in here.
            const QString last = scene.folder() + u"/ended"_s;
            for (int tries = 0; tries < kPatience && !QFile::exists(last); ++tries) {
                QThread::sleep(std::chrono::milliseconds{1});
            }
            QThread::sleep(std::chrono::milliseconds{100});
            QCOMPARE(watched.fractions.size(), 0);
            QVERIFY(QTest::qWaitFor([&watched] { return !watched.run.busy(); }, kPatience));
            QCOMPARE(watched.failures.size(), 0);
            QVERIFY(started);
            QCOMPARE(watched.finishes.size(), 2);
            QCOMPARE(watched.done.size(), 3);
        }
    }

    /// A slot may show a dialog, and Blender be done before it is closed.
    void a_slot_that_handles_events_is_told_the_rest_in_order() {
        const Scene scene(kGood, 2);
        Watched watched;
        // The time a slot takes is not a silence of Blender's.
        watched.run.set_stall_limit(std::chrono::seconds{5});
        bool gone = false;
        bool told_too_soon = false;
        connect(&watched.run, &RenderRun::shot_done, &watched.run, [&](std::size_t shot) {
            if (shot == 0) {
                gone = QTest::qWaitFor([&scene] { return scene.is_free(); }, kPatience);
                QTest::qWait(5500);
                told_too_soon = watched.done.size() != 1 || !watched.finishes.isEmpty() ||
                                !watched.failures.isEmpty() || !watched.run.busy();
            }
        });
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QVERIFY(gone);
        QVERIFY(!told_too_soon);
        QCOMPARE(watched.ends(), u"finished"_s);
        QCOMPARE(watched.done.size(), 2);
        QCOMPARE(watched.done.at(1).at(0).value<std::size_t>(), std::size_t{1});
    }

    /// Another program may hold a finished picture for a moment: the render
    /// goes on, and the picture is told of as soon as it can be read, not once
    /// every other is made.
    void a_finished_picture_that_cannot_be_opened_yet_is_told_of_later() {
        const Variable variable(kBehaviour, "held");
        const Scene scene(kGood, 2);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait_for_batches(kGoodBatches + 1));
        QVERIFY(watched.run.busy());
        QCOMPARE(watched.done.size(), 0);
        scene.go();
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
        QCOMPARE(watched.done.size(), 2);
        QCOMPARE(watched.done.at(0).at(0).value<std::size_t>(), std::size_t{0});
        QCOMPARE(qRed(watched.done.at(0).at(1).value<QImage>().pixel(0, 0)), 255);
    }

    /// Blender may say nothing for a long time meanwhile.
    void a_finished_picture_is_tried_again_while_blender_is_silent() {
        const Variable variable(kBehaviour, "held");
        const Scene scene(kGood, 1);
        Watched watched;
        watched.run.set_stall_limit(std::chrono::minutes{1});  // Looks every 3 s.
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait_for_batches(kGoodBatches));
        QCOMPARE(watched.done.size(), 0);
        scene.go();
        QVERIFY(QTest::qWaitFor(
            [&watched] { return !watched.done.isEmpty() || !watched.run.busy(); }, kPatience));
        QCOMPARE(watched.done.size(), 1);
        QVERIFY(watched.run.busy());
    }

    void a_blender_that_says_nothing_is_ended_data() {
        QTest::addColumn<QByteArray>("behaviour");
        QTest::newRow("from the start") << "mute"_ba;
        QTest::newRow("after a picture") << "stall"_ba;
    }

    void a_blender_that_says_nothing_is_ended() {
        QFETCH(const QByteArray, behaviour);
        const Variable variable(kBehaviour, behaviour);
        const Scene scene(kGood, 1);
        Watched watched;
        watched.run.set_stall_limit(std::chrono::milliseconds{500});
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"Blender stopped answering, and was ended"_s);
        QVERIFY(scene.is_free());
    }

    /// A render longer than the limit is not a silence longer than it.
    void a_blender_that_goes_on_talking_is_left_alone() {
        const Variable variable(kBehaviour, "slow");
        const Scene scene(kGood, 1);
        Watched watched;
        // Its 8 batches take 8 s, a second each: a slow computer has five to
        // spare on any.
        watched.run.set_stall_limit(std::chrono::seconds{6});
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
    }

    void the_silence_allowed_goes_by_the_largest_picture() {
        const auto limit = [](std::uint32_t width, std::uint32_t height) {
            const std::vector<render::Shot> shots{
                render::testing::shot(core::StandardView::Top, 100, 100),
                render::testing::shot(core::StandardView::Top, width, height)};
            return RenderRun::stall_limit(shots);
        };
        QCOMPARE(limit(1000, 1000), std::chrono::minutes{20});
        QCOMPARE(limit(4000, 2000), std::chrono::minutes{90});
        // The largest there is overflows nothing.
        QVERIFY(limit(8192, 8192) > std::chrono::hours{11});
        QVERIFY(limit(8192, 8192) < std::chrono::hours{12});
    }

    void what_is_not_the_scripts_is_passed_over() {
        const Variable variable(kBehaviour, "noisy");
        const Scene scene(kGood, 1);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
        QVERIFY(watched.previews.size() <= kGoodBatches - 1);
        QCOMPARE(watched.done.size(), 1);
    }

    /// On Windows another program may hold the picture's place.
    void a_preview_that_is_not_there_is_missed_and_no_more() {
        const Variable variable(kBehaviour, "lost");
        const Scene scene(kGood, 1);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait_for_batches(2));
        QCOMPARE(watched.previews.size(), 0);
        scene.go();
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
        QCOMPARE(watched.done.size(), 1);
    }

    void variables_that_would_change_a_render_are_kept_from_it() {
        const Variable colours("BLENDER_OCIO", "/some/config.ocio");
        const Scene scene(kDraft, 1);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
    }

    void the_scripts_file_can_be_deleted() {
        const Scene scene(kDraft, 1);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QFile script(scene.folder() + u"/render_scene.py"_s);
        QVERIFY(script.permissions().testFlag(QFile::WriteUser));
        QVERIFY(script.open(QIODevice::ReadOnly));
        QVERIFY(script.readAll().contains("import bpy"));
        script.close();
        QVERIFY(QDir(scene.folder()).removeRecursively());
    }

    // Ending it -------------------------------------------------------------

    void a_stop_keeps_the_picture_so_far() {
        const Variable variable(kBehaviour, "stall");
        const Scene scene(kGood, 2);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait_for_preview());
        watched.run.stop();
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
        QCOMPARE(watched.done.size(), 0);
        // What was told of is the picture so far: the first batch's.
        QCOMPARE(watched.previews.size(), 1);
        QCOMPARE(watched.previews.first().at(0).value<std::size_t>(), std::size_t{0});
        const auto kept = watched.previews.first().at(1).value<QImage>();
        QCOMPARE(qRed(kept.pixel(0, 0)), grey_of(1, kGoodBatches));
        QCOMPARE(QImage(scene.folder() + u"/shot0.png"_s).size(), QSize(kWidth, kHeight));
        QVERIFY(scene.is_free());
    }

    void a_stop_with_no_picture_keeps_nothing() {
        const Variable variable(kBehaviour, "blind");
        const Scene scene(kGood, 1);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait_for_batches(1));
        watched.run.stop();
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"Stopped before there was a picture"_s);
        QVERIFY(scene.is_free());
    }

    /// A preview missed because another program held the file is not a picture
    /// that does not exist.
    void a_stop_keeps_a_picture_that_could_not_be_opened_before() {
        const Variable variable(kBehaviour, "lost");
        const Scene scene(kGood, 1);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait_for_batches(2));
        QCOMPARE(watched.previews.size(), 0);
        QImage image(kWidth, kHeight, QImage::Format_RGB888);
        image.fill(Qt::gray);
        QVERIFY(image.save(scene.folder() + u"/shot0.png"_s));
        watched.run.stop();
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
        QCOMPARE(watched.previews.size(), 1);
        QCOMPARE(watched.done.size(), 0);
    }

    /// A shot rendered to the end is not lost for its picture having had to
    /// wait aside, with another shot after it or none (#184): it is told of at
    /// once, and stays through a stop.
    void a_finished_picture_left_aside_is_told_of_at_once_data() {
        QTest::addColumn<int>("shots");
        QTest::newRow("the only one") << 1;
        QTest::newRow("the first of two") << 2;
    }

    void a_finished_picture_left_aside_is_told_of_at_once() {
        QFETCH(const int, shots);
        const Variable variable(kBehaviour, "left");
        const Scene scene(kGood, shots);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(QTest::qWaitFor([&watched] { return !watched.done.isEmpty(); }, kPatience));
        QVERIFY(watched.run.busy());
        QCOMPARE(watched.done.at(0).at(0).value<std::size_t>(), std::size_t{0});
        QCOMPARE(qRed(watched.done.at(0).at(1).value<QImage>().pixel(0, 0)), 255);
        watched.run.stop();
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
        QCOMPARE(watched.done.size(), 1);
        const QImage kept(RenderRun::picture_file(scene.folder(), 0, true));
        QCOMPARE(qRed(kept.pixel(0, 0)), 255);
    }

#ifdef Q_OS_UNIX
    /// A user may start Blender through a script of their own, whose end would
    /// not be Blender's.
    void a_cancel_ends_the_blender_under_a_script() {
        const Variable variable(kBehaviour, "stall");
        Scene scene(kGood, 1);
        QFile script(scene.home.filePath(u"blender"_s));
        QVERIFY(script.open(QIODevice::WriteOnly));
        script.write("#!/bin/sh\n\"" + fake_blender().toUtf8() + "\" \"$@\"\nexit $?\n");
        script.close();
        QVERIFY(script.setPermissions(script.permissions() | QFile::ExeOwner));
        const auto blender = check_blender(script.fileName());
        QVERIFY2(blender.has_value(), qPrintable(blender.error_or(QString())));
        scene.blender = *blender;
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait_for_preview());
        watched.run.cancel();
        QVERIFY(watched.wait());
        // Its parent is gone, so the system takes it away in its own time.
        QVERIFY(QTest::qWaitFor([&scene] { return scene.is_free(); }));
    }
#endif

    void a_cancel_ends_the_process_and_tells_of_nothing_more() {
        const Variable variable(kBehaviour, "stall");
        const Scene scene(kGood, 1);
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait_for_preview());
        // After a stop too, which it wins over.
        watched.run.stop();
        watched.run.cancel();
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"Cancelled"_s);
        QCOMPARE(watched.failures.size(), 1);
        QCOMPARE(watched.previews.size(), 1);
        QVERIFY(scene.is_free());
        QVERIFY(QDir(scene.folder()).removeRecursively());
    }

    /// A cancel from the first line's own slot: the rest of what has come is
    /// not told of.
    void a_cancel_from_a_slot_holds_at_once() {
        const Scene scene(kGood, 1);
        Watched watched;
        connect(&watched.run, &RenderRun::progressed, &watched.run,
                [&watched] { watched.run.cancel(); });
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"Cancelled"_s);
        QCOMPARE(watched.fractions.size(), 1);
        QCOMPARE(watched.previews.size(), 0);
        QCOMPARE(watched.done.size(), 0);
        QVERIFY(scene.is_free());
    }

    void a_cancel_before_blender_is_up_ends_it() {
        const Scene scene(kGood, 1);
        Watched watched;
        QVERIFY(watched.start(scene));
        watched.run.cancel();
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"Cancelled"_s);
        QVERIFY(scene.is_free());
    }

    void with_no_render_there_is_nothing_to_end() {
        Watched watched;
        watched.run.stop();
        watched.run.cancel();
        QCOMPARE(watched.failures.size(), 0);
        const Scene scene(kDraft, 1);
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
    }

    void destroying_it_ends_the_process() {
        const Variable variable(kBehaviour, "stall");
        const Scene scene(kGood, 1);
        int told = 0;
        {
            Watched watched;
            QVERIFY(watched.start(scene));
            QVERIFY(watched.wait_for_preview());
            QVERIFY(!scene.is_free());
            const auto count = [&told] { ++told; };
            connect(&watched.run, &RenderRun::finished, this, count);
            connect(&watched.run, &RenderRun::failed, this, count);
        }
        QVERIFY(scene.is_free());
        QCOMPARE(told, 0);
    }

    // Saving the scene ------------------------------------------------------

    void a_scene_is_saved_for_blender_and_nothing_rendered() {
        constexpr std::size_t kLast = 1;
        const Scene scene(kGood, 2);
        const QString saved = scene.folder() + u'/' + RenderRun::kBlendFile;
        Watched watched;
        // Twice: the second takes the first one's place.
        for (int time = 1; time <= 2; ++time) {
            const auto started = watched.run.save_blend(scene.blender, scene.folder(), kLast);
            QVERIFY2(started.has_value(), qPrintable(started.error_or(QString())));
            QVERIFY(watched.run.busy());
            QVERIFY(!watched.run.save_blend(scene.blender, scene.folder(), kLast));
            QVERIFY(watched.wait());
            QCOMPARE(watched.finishes.size(), time);
            QCOMPARE(watched.failures.size(), 0);
            QFile file(saved);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(QJsonDocument::fromJson(file.readAll())[u"shown"_s].toInt(), 1);
        }
        QCOMPARE(watched.fractions.size(), 0);
        QCOMPARE(watched.previews.size() + watched.done.size(), 0);
        QVERIFY(!QFileInfo::exists(scene.folder() + u"/shot0.png"_s));
        // And it renders after it, as before.
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.done.size(), 2);
    }

    void a_scene_that_is_not_saved_is_told_of_data() {
        QTest::addColumn<QByteArray>("behaviour");
        QTest::addColumn<QString>("reason");
        QTest::newRow("an error") << "error"_ba
                                  << u"Blender could not render: Error: no space left"_s;
        QTest::newRow("no file") << "unfinished"_ba << u"Blender ended without saving the scene"_s;
        QTest::newRow("silence") << "mute"_ba << u"Blender stopped answering, and was ended"_s;
    }

    /// With a file left by an earlier save, which must not pass for this one's.
    void a_scene_that_is_not_saved_is_told_of() {
        QFETCH(const QByteArray, behaviour);
        QFETCH(const QString, reason);
        const Variable variable(kBehaviour, behaviour);
        const Scene scene(kGood, 1);
        QFile earlier(scene.folder() + u'/' + RenderRun::kBlendFile);
        QVERIFY(earlier.open(QIODevice::WriteOnly));
        earlier.close();
        Watched watched;
        if (behaviour == "mute") {
            watched.run.set_stall_limit(std::chrono::milliseconds{500});
        }
        QVERIFY(watched.run.save_blend(scene.blender, scene.folder(), 0).has_value());
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), reason);
        QVERIFY(scene.is_free());
    }

    void a_stop_of_a_save_is_a_cancel() {
        const Variable variable(kBehaviour, "mute");
        const Scene scene(kGood, 1);
        Watched watched;
        QVERIFY(watched.run.save_blend(scene.blender, scene.folder(), 0).has_value());
        watched.run.stop();
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"Cancelled"_s);
        QVERIFY(scene.is_free());
    }

    // The real one ----------------------------------------------------------

    /// Not a gate: it runs where LILIVY_BLENDER names a Blender, before the
    /// push of a change to the script, the scene's files or the run
    /// (CONTRIBUTING.md).
    void the_real_blender_renders_a_scene() {
        if (qEnvironmentVariableIsEmpty(kBlenderVariable)) {
            QSKIP("LILIVY_BLENDER is not set: the real Blender was not run");
        }
        const auto blender = find_blender();
        QVERIFY2(blender.has_value(), qPrintable(blender.error_or(QString())));
        Scene scene(kGood, 2, kRealScale);
        scene.blender = *blender;
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
        QCOMPARE(watched.done.size(), 2);
        QCOMPARE(watched.fractions.size(), 2 * kGoodBatches);
        QVERIFY(watched.previews.size() > 0);
        for (int shot = 0; shot < 2; ++shot) {
            const auto picture = watched.done.at(shot).at(1).value<QImage>();
            QCOMPARE(picture.size(), QSize((kWidth + shot) * kRealScale, kHeight * kRealScale));
            // Something is lit, and not all alike.
            QVERIFY(picture.pixel(picture.width() / 2, picture.height() / 2) !=
                    picture.pixel(0, 0));
        }
        QVERIFY(QDir(scene.folder()).removeRecursively());
    }

    /// The first shot has nowhere to be written, and the second is made.
    void the_real_blender_goes_on_after_a_shot_that_fails() {
        if (qEnvironmentVariableIsEmpty(kBlenderVariable)) {
            QSKIP("LILIVY_BLENDER is not set: the real Blender was not run");
        }
        const auto blender = find_blender();
        QVERIFY2(blender.has_value(), qPrintable(blender.error_or(QString())));
        Scene scene(kDraft, 2, kRealScale);
        scene.blender = *blender;
        QVERIFY(QDir(scene.folder()).mkpath(u"finished0.png/taken"_s));
        Watched watched;
        QVERIFY(watched.start(scene));
        QVERIFY(watched.wait());
        QCOMPARE(watched.lost.size(), 1);
        QCOMPARE(watched.lost.first().at(0).value<std::size_t>(), std::size_t{0});
        QCOMPARE(watched.done.size(), 1);
        QCOMPARE(watched.done.first().at(0).value<std::size_t>(), std::size_t{1});
        QVERIFY2(watched.ends().startsWith(u"Blender could not render: "_s),
                 qPrintable(watched.ends()));
    }

    void the_real_blender_saves_a_scene() {
        if (qEnvironmentVariableIsEmpty(kBlenderVariable)) {
            QSKIP("LILIVY_BLENDER is not set: the real Blender was not run");
        }
        const auto blender = find_blender();
        QVERIFY2(blender.has_value(), qPrintable(blender.error_or(QString())));
        const Scene scene(kGood, 1);
        Watched watched;
        QVERIFY(watched.run.save_blend(*blender, scene.folder(), 0).has_value());
        QVERIFY(watched.wait());
        QCOMPARE(watched.ends(), u"finished"_s);
        QVERIFY(QFileInfo(scene.folder() + u'/' + RenderRun::kBlendFile).size() > 0);
        QVERIFY(QDir(scene.folder()).removeRecursively());
    }

    void the_real_blender_is_stopped_and_cancelled() {
        if (qEnvironmentVariableIsEmpty(kBlenderVariable)) {
            QSKIP("LILIVY_BLENDER is not set: the real Blender was not run");
        }
        const auto blender = find_blender();
        QVERIFY2(blender.has_value(), qPrintable(blender.error_or(QString())));
        for (const bool stop : {true, false}) {
            Scene scene(kFinal, 1, kRealScale);
            scene.blender = *blender;
            Watched watched;
            QVERIFY(watched.start(scene));
            QVERIFY(watched.wait_for_preview());
            stop ? watched.run.stop() : watched.run.cancel();
            QVERIFY(watched.wait());
            QCOMPARE(watched.ends(), stop ? u"finished"_s : u"Cancelled"_s);
            QCOMPARE(watched.done.size(), 0);
            QVERIFY(!QImage(scene.folder() + u"/shot0.png"_s).isNull());
            // Windows deletes no file a process still holds.
            QVERIFY(QDir(scene.folder()).removeRecursively());
        }
    }
};

int run_render_run_tests(int argc, char** argv) {
    RenderRunTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "render_run_test.moc"
