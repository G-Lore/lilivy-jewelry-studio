// SPDX-License-Identifier: GPL-3.0-or-later
// Finding Blender, with the stand-in for it (fake_blender.cpp).
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>
#include <QtEnvironmentVariables>

#include <expected>
#include <thread>

#include "lilivy/render/progress.hpp"
#include "lilivy/ui/blender.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

constexpr auto kBehaviour = "LILIVY_FAKE_BLENDER";
constexpr auto kBlenderVariable = "LILIVY_BLENDER";

QString fake_blender() { return QString::fromUtf8(LILIVY_FAKE_BLENDER_PATH); }

/// Gives an environment variable a value, and its own back at the end.
class Variable final {
public:
    Variable(const char* name, const QByteArray& value) : name_{name}, own_{qgetenv(name)} {
        qputenv(name, value);
    }
    Variable(const Variable&) = delete;
    Variable& operator=(const Variable&) = delete;
    Variable(Variable&&) = delete;
    Variable& operator=(Variable&&) = delete;
    ~Variable() {
        if (own_.isNull()) {
            qunsetenv(name_);
        } else {
            qputenv(name_, own_);
        }
    }

private:
    const char* name_;
    QByteArray own_;
};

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
};

int run_render_run_tests(int argc, char** argv) {
    RenderRunTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "render_run_test.moc"
