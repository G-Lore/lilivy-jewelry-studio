// SPDX-License-Identifier: GPL-3.0-or-later
// A stand-in for Blender, for the tests of what runs it: no gate may need the
// real one (ADR028). It answers the two command lines Lilivy gives Blender,
// `--version` and the one that renders a scene, and refuses any other. For a
// scene it reads scene.json and does what render_scene.py does as seen from
// outside: the same files, the same lines, one picture to every batch, a flat
// grey that is lighter the more samples it has (grey_of).
//
// Told `-- --blend <shot>` besides, it renders nothing, and leaves a file
// scene.blend that holds the scene's scene.json, and the shot as `shown`.
//
// LILIVY_FAKE_BLENDER in its environment says how it behaves:
//
//   (not set)   Blender 5.3.1, whose renders succeed
//   old         Blender 4.0.2
//   stranger    some other program, which prints no version of Blender's
//   error       fails as a Python error does, once the first shot is done
//   skip        cannot make the first shot, says why after its first picture,
//               goes on with the others, and fails at the end as `error` does
//   partway     fails as `error` does, after the first picture of the second shot
//   broken      fails with an exit code and no word of why
//   crash       crashes after the first picture
//   late        crashes once every picture is made
//   linger      says nothing more once every picture is made, and stays
//   stall       says nothing more after the first picture, and stays
//   pause       says nothing more after the first picture of the second shot
//   slow        takes a second over every batch
//   mute        says nothing at all, and stays
//   blind       says nothing more after the first batch, before any picture
//   truncated   leaves half the file of the first finished picture
//   small       makes pictures of another size than asked for
//   unfinished  ends well without the last shot's last picture, or without
//               saving the scene
//   lost        tells of a first picture that is not there, and goes on after the
//               second batch once there is a file `go` in the folder
//   held        tells of the first shot's last picture, and puts it in its place
//               only once the second shot has begun and there is a file `go`;
//               with no second shot, once there is that file, and stays
//   left        is kept from putting that picture in its place, as the script
//               is on Windows by a program that holds the file: leaves it in
//               finished0.png, says that it waits, and stays in the second
//               shot, or at the end if there is none
//   aside       is kept from it as `left` is, goes on with the other shots, and
//               puts it there at the end, once there is a file `go`
//   kept        is kept from it as `left` is, goes on with the other shots, and
//               says at the end that the first has failed, as the script does if
//               its place never comes free, and fails; no program can open that
//               picture before then, where a file can be closed to its owner
//   noisy       prints much that is not ours, and lines of ours that cannot be
//
// When every picture is made it leaves a file `ended`, the last thing it does.
// While it renders it holds the lock `fake.lock` in the scene's folder, by
// which a test sees whether it is still there.
#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QtEnvironmentVariables>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <system_error>
#include <thread>

#include "fake_blender.hpp"

namespace {

using namespace Qt::StringLiterals;

void print(const QByteArray& text) {
    std::fwrite(text.constData(), 1, static_cast<std::size_t>(text.size()), stdout);
    std::fflush(stdout);
}

/// Ends the process as a crash does, with no dialog on Windows.
[[noreturn]] void crash() {
#ifdef Q_OS_WIN
    std::_Exit(static_cast<int>(0xC0000005U));
#else
    std::raise(SIGKILL);
    std::abort();
#endif
}

/// Says nothing and stays, until it is ended; not for ever, should the test
/// that started it die.
[[noreturn]] void stay() {
    std::this_thread::sleep_for(std::chrono::minutes{10});
    std::_Exit(4);
}

/// Waits for a file to be there, as long as `stay` stays.
void wait_for(const QString& path) {
    constexpr std::chrono::milliseconds kStep{5};
    for (std::chrono::milliseconds waited{0}; !QFile::exists(path); waited += kStep) {
        if (waited > std::chrono::minutes{10}) {
            std::_Exit(4);
        }
        std::this_thread::sleep_for(kStep);
    }
}

/// Puts a file in the place of another in one step, as the script does. A
/// reader on Windows may have the last one open for a moment.
bool replace(const QString& source, const QString& target) {
    std::error_code error;
    for (int tries = 0; tries < 1000; ++tries) {
        std::filesystem::rename(source.toStdU16String(), target.toStdU16String(), error);
        if (!error) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{5});
    }
    return false;
}

/// Fails as a script does under `--python-exit-code 1`.
int fail(const QByteArray& reason) {
    print("Traceback (most recent call last):\n  File \"render_scene.py\", line 1, in <module>\n" +
          reason + "\n\nError: script failed, file: 'render_scene.py', exiting.\nBlender quit\n");
    return 1;
}

/// Removes a file, for as long as `replace` tries.
bool remove(const QString& path) {
    for (int tries = 0; tries < 1000 && QFile::exists(path); ++tries) {
        if (!QFile::remove(path)) {
            std::this_thread::sleep_for(std::chrono::milliseconds{5});
        }
    }
    return !QFile::exists(path);
}

int render(const QDir& folder, const QByteArray& behaviour, std::optional<qsizetype> shown) {
    QLockFile lock(folder.filePath(u"fake.lock"_s));
    if (!lock.tryLock()) {
        return fail("RuntimeError: another render has this folder");
    }
    if (!QFileInfo::exists(folder.filePath(u"render_scene.py"_s))) {
        return fail("FileNotFoundError: the script is not in the folder");
    }
    QFile file(folder.filePath(u"scene.json"_s));
    if (!file.open(QIODevice::ReadOnly)) {
        return fail("FileNotFoundError: scene.json");
    }
    QJsonObject scene = QJsonDocument::fromJson(file.readAll()).object();
    const int samples = scene[u"samples"_s].toInt();
    const int batch = scene[u"batch"_s].toInt();
    const QJsonArray shots = scene[u"shots"_s].toArray();
    if (samples <= 0 || batch <= 0 || shots.isEmpty()) {
        return fail("ValueError: scene.json is not a scene");
    }

    if (behaviour == "mute") {
        stay();
    }
    if (shown) {
        if (*shown < 0 || *shown >= shots.size()) {
            return fail("IndexError: list index out of range");
        }
        if (behaviour == "error") {
            return fail("RuntimeError: Error: no space left");
        }
        if (behaviour == "unfinished") {
            return 0;
        }
        scene[u"shown"_s] = *shown;
        const QByteArray written = QJsonDocument(scene).toJson();
        QFile blend(folder.filePath(u"scene.blend"_s));
        const bool saved =
            blend.open(QIODevice::WriteOnly) && blend.write(written) == written.size();
        blend.close();
        return saved ? 0 : fail("OSError: the scene cannot be saved");
    }
    if (behaviour == "noisy") {
        print("lilivy picture 99 32 32\nlilivy picture 0 1 0\nlilivy\n\xFF\xFE\x80 not text\n");
        print(QByteArray(200'000, 'x') + "\n");
    }
    for (qsizetype index = 0; index < shots.size(); ++index) {
        const QJsonObject shot = shots[index].toObject();
        const QByteArray place = QByteArray::number(index);
        const QString picture = folder.filePath(u"shot%1.png"_s.arg(index));
        const QString aside = folder.filePath(u"finished%1.png"_s.arg(index));
        for (int done = batch; done <= samples; done += batch) {
            const QByteArray numbers =
                place + ' ' + QByteArray::number(done) + ' ' + QByteArray::number(samples) + '\n';
            print("00:01.000  render           | Saved: 'batch.exr'\n");
            if (behaviour == "slow") {
                std::this_thread::sleep_for(std::chrono::seconds{1});
            }
            print("lilivy progress " + numbers);
            if (index == 1 && behaviour == "left") {
                stay();
            }
            if (index == 1 && done == batch && behaviour == "held") {
                wait_for(folder.filePath(u"go"_s));
                replace(folder.filePath(u"finished0.png"_s), folder.filePath(u"shot0.png"_s));
            }
            if (behaviour == "blind") {
                stay();
            }
            if (behaviour == "lost" && done == batch) {
                print("lilivy picture " + numbers);
                continue;
            }
            if (behaviour == "lost" && done == 2 * batch) {
                wait_for(folder.filePath(u"go"_s));
            }
            const bool whole = done == samples;
            if (behaviour == "unfinished" && whole && index == shots.size() - 1) {
                return 0;
            }
            const int smaller = behaviour == "small" ? 1 : 0;
            QImage image(shot[u"width"_s].toInt() - smaller, shot[u"height"_s].toInt(),
                         QImage::Format_RGB888);
            const int grey = lilivy::ui::test::grey_of(done, samples);
            image.fill(qRgb(grey, grey, grey));
            if (!image.save(aside, "PNG")) {
                return fail("OSError: the picture cannot be written");
            }
            if (behaviour == "truncated" && whole) {
                QFile half(aside);
                half.resize(half.size() / 2);
            }
            if (index == 0 && whole &&
                (behaviour == "left" || behaviour == "aside" || behaviour == "kept")) {
                if (behaviour == "kept") {
                    QFile::setPermissions(aside, {});
                }
                print("lilivy waiting " + numbers);
                continue;
            }
            if (index == 0 && whole && behaviour == "held") {
                // The one so far is out of the way, so that what is told of is
                // not there.
                if (!remove(picture)) {
                    return fail("PermissionError: the picture cannot be removed");
                }
                print("lilivy picture " + numbers);
                continue;
            }
            if (!replace(aside, picture)) {
                return fail("PermissionError: the picture cannot be put in its place");
            }
            print("lilivy picture " + numbers);
            if (index == 0 && behaviour == "skip") {
                print("lilivy failed 0 Error: no space left\n");
                break;
            }
            if (behaviour == "partway" && index == 1) {
                return fail("RuntimeError: Error: no space left");
            }
            if (behaviour == "crash") {
                crash();
            }
            if (behaviour == "stall" || (behaviour == "pause" && index == 1)) {
                stay();
            }
        }
        if (behaviour == "error") {
            return fail("RuntimeError: Error: no space left");
        }
        if (behaviour == "broken") {
            return 7;
        }
    }
    if (behaviour == "skip") {
        return fail("RuntimeError: Error: no space left");
    }
    if (behaviour == "aside") {
        wait_for(folder.filePath(u"go"_s));
        replace(folder.filePath(u"finished0.png"_s), folder.filePath(u"shot0.png"_s));
    }
    if (behaviour == "kept") {
        print("lilivy failed 0 shot0.png is held open by another program\n");
        // Long enough for that to be read first.
        std::this_thread::sleep_for(std::chrono::milliseconds{200});
        QFile::setPermissions(folder.filePath(u"finished0.png"_s),
                              QFile::ReadOwner | QFile::WriteOwner);
        return fail("RuntimeError: shot0.png is held open by another program");
    }
    if (behaviour == "late") {
        crash();
    }
    if (behaviour == "held" && shots.size() == 1) {
        wait_for(folder.filePath(u"go"_s));
        replace(folder.filePath(u"finished0.png"_s), folder.filePath(u"shot0.png"_s));
        stay();
    }
    if (behaviour == "linger" || behaviour == "left") {
        stay();
    }
    print("\nBlender quit\n");
    QFile ended(folder.filePath(u"ended"_s));
    return ended.open(QIODevice::WriteOnly) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    // For its arguments, which on Windows argv has in a narrow encoding.
    const QCoreApplication application(argc, argv);
    QStringList arguments = QCoreApplication::arguments().sliced(1);
    const QByteArray behaviour = qgetenv("LILIVY_FAKE_BLENDER");

    if (arguments == QStringList{u"--version"_s}) {
        if (behaviour == "stranger") {
            print("GNU bash, version 5.2.21(1)-release\n");
        } else {
            print(behaviour == "old" ? "Blender 4.0.2\n" : "Blender 5.3.1\n");
            print("\tbuild date: 2026-12-08\n");
        }
        return 0;
    }

    const QStringList options{u"--background"_s,
                              u"--factory-startup"_s,
                              u"--offline-mode"_s,
                              u"--python-exit-code"_s,
                              u"1"_s,
                              u"--python"_s};
    std::optional<qsizetype> shown;
    if (const qsizetype ours = arguments.indexOf(u"--blend"_s); ours >= 0) {
        bool number = false;
        shown = arguments.last().toLongLong(&number);
        if (!number || ours != arguments.size() - 2 || arguments.at(ours - 1) != u"--"_s) {
            return fail("ValueError: --blend and a shot are the script's to read, not Blender's");
        }
        arguments.resize(ours - 1);
    }
    if (arguments.size() != options.size() + 1 || arguments.first(options.size()) != options) {
        return fail("ValueError: not the command line of a render");
    }
    const QStringList variables = QProcessEnvironment::systemEnvironment().keys();
    for (const QString& name : variables) {
        if (name.startsWith(u"BLENDER_"_s)) {
            return fail("ValueError: " + name.toUtf8() + " would change the render");
        }
    }
    return render(QFileInfo(arguments.last()).absoluteDir(), behaviour, shown);
}
