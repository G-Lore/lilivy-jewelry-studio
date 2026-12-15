// SPDX-License-Identifier: GPL-3.0-or-later
// The commands that make and seat a jewel's settings, on the command panel
// alone (no main window, which Valgrind makes costly): what they make, how
// it is named and layered, what they refuse, and one undo step each.
#include <QLineEdit>
#include <QObject>
#include <QPlainTextEdit>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTest>

#include <array>
#include <span>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/viewport_grid.hpp"
#include "suites.hpp"
#include "wait_for_job.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

constexpr core::ObjectRole kSilver{core::Metal{.alloy = core::Alloy::Sterling925}};

/// A command panel on a document of its own, and what a test does with it:
/// type a line, select objects, read the model and the log.
struct Bench {
    DocumentController document;
    ViewportGrid grid;
    CommandPanel panel{document, grid};

    // What a user does: types `line` into the input and presses Enter.
    void type(const QString& line) const {
        auto* input = panel.findChild<QLineEdit*>(u"command_input"_s);
        if (input == nullptr) {
            qFatal("The command panel has no command_input");
        }
        QTest::keyClicks(input, line);
        QTest::keyClick(input, Qt::Key_Return);
    }

    [[nodiscard]] QString last_logged() const {
        const auto* log = panel.findChild<QPlainTextEdit*>(u"command_log"_s);
        if (log == nullptr) {
            qFatal("The command panel has no command_log");
        }
        return log->toPlainText().split(u'\n').last();
    }

    [[nodiscard]] std::span<const geometry::Object> objects() const {
        return document.document().model().objects();
    }

    /// The id of the object added last.
    [[nodiscard]] geometry::ObjectId last_added() const { return objects().back().id; }

    void select(std::span<const geometry::ObjectId> ids) { document.set_selection(ids); }

    /// A layer named `name`, made current: what comes next is added on it.
    void on_layer(const QString& name) const {
        type(u"layer new "_s + name);
        type(u"layer current "_s + name);
    }
};

class SettingsTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // Every test starts from the default settings (all ui tests share one
    // file).
    void init() { QSettings{}.clear(); }

    // #93: a part picked before a metal plate and united with it leaves one
    // body that is still the plate: its metal, its name and its layer, as
    // an intersection does too. Picked the other way round, the same.
    void union_keeps_the_metal_whatever_the_order() {
        Bench bench;
        bench.on_layer(u"Shank"_s);
        bench.type(u"box 20 20 2"_s);
        const geometry::ObjectId plate = bench.last_added();
        const core::LayerId shank = bench.objects().back().layer;
        bench.select(std::array{plate});
        bench.type(u"metal sterling-925"_s);
        bench.on_layer(u"Parts"_s);
        bench.type(u"sphere 2,2 3"_s);  // Into the plate's corner.
        const geometry::ObjectId sphere = bench.last_added();

        for (const QString& line : {u"union"_s, u"intersection"_s}) {
            for (const auto& picks : {std::array{sphere, plate}, std::array{plate, sphere}}) {
                bench.select(picks);
                bench.type(line);
                QVERIFY(wait_for_job(bench.document));
                QCOMPARE(bench.objects().size(), 1U);
                const geometry::Object& made = bench.objects().front();
                QCOMPARE(made.name, "Box");
                QVERIFY(made.layer == shank);
                QVERIFY(made.role == kSilver);
                bench.type(u"undo"_s);
                QCOMPARE(bench.objects().size(), 2U);
            }
        }
    }

    // Two alloys are not made one body: the union is refused before it
    // starts, naming both, and the model is left as it was.
    void union_refuses_two_alloys() {
        Bench bench;
        bench.type(u"box 20 20 2"_s);
        const geometry::ObjectId silver = bench.last_added();
        bench.select(std::array{silver});
        bench.type(u"metal sterling-925"_s);
        bench.type(u"box 5 5 5"_s);
        const geometry::ObjectId platinum = bench.last_added();
        bench.select(std::array{platinum});
        bench.type(u"metal platinum-950"_s);
        bench.type(u"sphere 2,2 3"_s);
        const geometry::ObjectId plain = bench.last_added();

        struct Attempt {
            QString line;
            std::vector<geometry::ObjectId> picks;
        };
        for (const Attempt& attempt :
             {Attempt{.line = u"union"_s, .picks = {plain, silver, platinum}},
              Attempt{.line = u"intersection"_s, .picks = {silver, platinum}}}) {
            bench.select(attempt.picks);
            bench.type(attempt.line);
            QVERIFY(!bench.document.busy());
            QCOMPARE(bench.last_logged(),
                     u"Cannot make one body of Sterling silver 925 and Platinum 950: give them "
                     "one alloy first"_s);
            QCOMPARE(bench.objects().size(), 3U);
        }
    }
};

}  // namespace

int run_settings_tests(int argc, char** argv) {
    SettingsTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "settings_test.moc"
