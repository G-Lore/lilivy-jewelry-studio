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
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/layer_colours.hpp"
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

    /// The object `id`, which the model holds.
    [[nodiscard]] const geometry::Object& object(geometry::ObjectId id) const {
        const auto found = document.document().model().object(id);
        if (!found) {
            qFatal("The model has no such object");
        }
        return found->get();
    }

    [[nodiscard]] double volume(geometry::ObjectId id) const {
        return geometry::volume(object(id).shape).value_or(-1.0);
    }

    /// A 20 x 20 x 2 mm sterling silver plate from the origin, on a layer
    /// "Shank", made current.
    [[nodiscard]] geometry::ObjectId plate() {
        on_layer(u"Shank"_s);
        type(u"box 20 20 2"_s);
        const geometry::ObjectId made = last_added();
        select(std::array{made});
        type(u"metal sterling-925"_s);
        select({});
        return made;
    }

    /// A round brilliant diamond of `size` mm set at `at`, table up, on the
    /// current layer: the cheapest gem to cut a seat for (a turned cutter).
    geometry::ObjectId round_gem(const core::Point3& at, double size = 2.0) {
        const auto gem = core::Gem::make(core::Cut::RoundBrilliant,
                                         core::GemSize::diameter(core::Millimetres{size}).value(),
                                         core::GemMaterial::Diamond,
                                         core::Frame::make(at, {.x = 0.0, .y = 0.0, .z = 1.0},
                                                           {.x = 1.0, .y = 0.0, .z = 0.0})
                                             .value())
                             .value();
        auto added = geometry::Edit::add_gem(
            "Round Diamond", document.document().layers().current(), gem, core::Millimetres{0.05});
        if (!added || !document.push(*std::move(added))) {
            qFatal("A round gem was refused");
        }
        return last_added();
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

    // #112: `cut gems` takes the seats of two gems out of the plate picked
    // first, in one job and one undo step. The plate keeps its name, layer
    // and metal and loses volume; the gems stay, unchanged, and no cutter
    // is left. One undo gives the plate back whole.
    void cut_gems_seats_the_gems_in_one_step() {
        Bench bench;
        const geometry::ObjectId plate = bench.plate();
        const core::LayerId shank = bench.object(plate).layer;
        const double whole = bench.volume(plate);
        QVERIFY(std::abs(whole - 800.0) < 1e-6);
        const geometry::ObjectId first = bench.round_gem({.x = 5.0, .y = 5.0, .z = 2.0});
        const geometry::ObjectId second = bench.round_gem({.x = 15.0, .y = 15.0, .z = 2.0});
        const core::ObjectRole first_role = bench.object(first).role;
        const core::ObjectRole second_role = bench.object(second).role;

        bench.select(std::array{plate, first, second});
        bench.type(u"cut gems"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(bench.last_logged(), u"Cut 2 seats"_s);
        QCOMPARE(bench.objects().size(), 3U);
        QVERIFY(bench.object(first).role == first_role);
        QVERIFY(bench.object(second).role == second_role);
        QCOMPARE(bench.object(first).revision, 0U);
        QCOMPARE(bench.object(second).revision, 0U);
        const geometry::Object& cut = bench.objects().back();
        QVERIFY(cut.id != plate);
        QCOMPARE(cut.name, "Box");
        QVERIFY(cut.layer == shank);
        QVERIFY(cut.role == kSilver);
        QVERIFY(!cut.mesh.triangles.empty());
        const double seated = bench.volume(cut.id);
        QVERIFY2(seated > 0.0 && seated < whole - 1.0, qPrintable(QString::number(seated)));

        bench.type(u"undo"_s);
        QCOMPARE(bench.objects().size(), 3U);
        QVERIFY(std::abs(bench.volume(plate) - whole) < 1e-6);
        QVERIFY(bench.object(first).role == first_role);
    }

    // Gems that do not touch the metal cut no seat: the job ends refused,
    // naming the metal, and leaves the plate as it was, with no step to
    // undo.
    void cut_gems_refuses_gems_that_miss_the_metal() {
        Bench bench;
        const geometry::ObjectId plate = bench.plate();
        const geometry::ObjectId above = bench.round_gem({.x = 5.0, .y = 5.0, .z = 12.0});
        bench.select(std::array{plate, above});
        bench.type(u"cut gems"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(bench.last_logged(), u"No gem touches 'Box': no seat was cut"_s);
        QCOMPARE(bench.objects().size(), 2U);
        QCOMPARE(bench.object(plate).revision, 0U);
    }

    // `cut gems` wants the metal first and only gems after it: a gem picked
    // first, anything else after the target, or too little selected is
    // refused, naming the object, and nothing starts.
    void cut_gems_refuses_what_it_cannot_seat() {
        Bench bench;
        const geometry::ObjectId plate = bench.plate();
        const geometry::ObjectId gem = bench.round_gem({.x = 5.0, .y = 5.0, .z = 2.0});
        bench.type(u"sphere 15,15 1"_s);
        const geometry::ObjectId sphere = bench.last_added();
        bench.type(u"line 0,0 5,5"_s);
        const geometry::ObjectId line = bench.last_added();
        const std::size_t count = bench.objects().size();

        struct Attempt {
            std::vector<geometry::ObjectId> picks;
            QString refused;
        };
        const std::array attempts{
            Attempt{.picks = {gem, plate},
                    .refused = u"'Round Diamond' is a gem: select the metal to cut "
                               "first, then the gems"_s},
            Attempt{.picks = {plate, gem, sphere},
                    .refused = u"'Sphere' is not a gem: select the metal first, then only gems"_s},
            Attempt{.picks = {line, gem},
                    .refused = u"'Line' is not a solid: select the metal to cut first, then the "
                               "gems"_s},
            Attempt{.picks = {plate},
                    .refused = u"Select the metal, then the gems to seat in it: 1 object is "
                               "selected"_s},
            Attempt{.picks = {},
                    .refused = u"Select the metal, then the gems to seat in it: 0 objects are "
                               "selected"_s}};
        for (const Attempt& attempt : attempts) {
            bench.select(attempt.picks);
            bench.type(u"cut gems"_s);
            QVERIFY(!bench.document.busy());
            QCOMPARE(bench.last_logged(), attempt.refused);
            QCOMPARE(bench.objects().size(), count);
        }
        QCOMPARE(bench.object(plate).revision, 0U);
    }

    // `head` on two gems makes two plain heads, one per gem, named after
    // it, on a Settings layer made with them, in one job and one undo step;
    // the gems stay as they were. A second `head` finds the layer made and
    // makes no other.
    void head_makes_a_head_per_gem_in_one_step() {
        Bench bench;
        const geometry::ObjectId first = bench.round_gem({.x = 0.0, .y = 0.0, .z = 0.0}, 1.5);
        const geometry::ObjectId second = bench.round_gem({.x = 10.0, .y = 0.0, .z = 0.0}, 1.5);
        const std::size_t layers = bench.document.document().layers().layers().size();

        bench.select(std::array{first, second});
        bench.type(u"head"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(bench.last_logged(), u"Added 2 heads"_s);
        QCOMPARE(bench.objects().size(), 4U);
        const auto settings = bench.document.document().layers().id_of(kSettingsLayer);
        QVERIFY(settings.has_value());
        QCOMPARE(bench.document.document().layers().layers().size(), layers + 1);
        for (const geometry::Object& head : bench.objects().subspan(2)) {
            QCOMPARE(head.name, "Head — Round Diamond");
            QVERIFY(head.layer == *settings);
            QVERIFY(head.role == core::ObjectRole{core::Plain{}});
            QVERIFY(geometry::is_solids(head.shape));
            QVERIFY(!head.mesh.triangles.empty());
        }
        QCOMPARE(bench.object(first).revision, 0U);

        bench.type(u"undo"_s);
        QCOMPARE(bench.objects().size(), 2U);
        QVERIFY(!bench.document.document().layers().id_of(kSettingsLayer).has_value());
        bench.type(u"redo"_s);

        bench.select(std::array{first});
        bench.type(u"head 3 0.5"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(bench.last_logged(), u"Added 1 head"_s);
        QCOMPARE(bench.objects().size(), 5U);
        QCOMPARE(bench.document.document().layers().layers().size(), layers + 1);
        QVERIFY(bench.objects().back().layer == *settings);

        // A typed wire carries the tips with it: a wire's diameter above the
        // stone, 1.5 mm rather than the standard wire's 0.6.
        bench.select(std::array{first});
        bench.type(u"head 4 1.5"_s);
        QVERIFY(wait_for_job(bench.document));
        const auto stone = core::bounds(bench.object(first).mesh);
        const auto thick = core::bounds(bench.objects().back().mesh);
        QVERIFY(stone.has_value() && thick.has_value());
        const double above = thick->max.z - stone->max.z;
        QVERIFY2(std::abs(above - 1.5) < 0.05, qPrintable(QString::number(above)));
    }

    // `head` takes gems only, and a count and a wire it can make: anything
    // else is refused, naming what, and nothing starts.
    void head_refuses_what_it_cannot_set() {
        Bench bench;
        const geometry::ObjectId gem = bench.round_gem({.x = 0.0, .y = 0.0, .z = 0.0}, 1.5);
        bench.type(u"sphere 15,15 1"_s);
        const geometry::ObjectId sphere = bench.last_added();
        const auto princess =
            core::Gem::make(core::Cut::Princess,
                            core::GemSize::diameter(core::Millimetres{4.0}).value(),
                            core::GemMaterial::Diamond, core::Frame::world())
                .value();
        auto added = geometry::Edit::add_gem("Princess Diamond",
                                             bench.document.document().layers().current(), princess,
                                             core::Millimetres{0.05});
        QVERIFY(added && bench.document.push(*std::move(added)));
        const geometry::ObjectId square = bench.last_added();
        const std::size_t count = bench.objects().size();

        struct Attempt {
            std::vector<geometry::ObjectId> picks;
            QString line;
            QString refused;
        };
        const std::array attempts{
            Attempt{.picks = {gem, sphere},
                    .line = u"head"_s,
                    .refused = u"'Sphere' is not a gem: select only gems to make their heads"_s},
            Attempt{.picks = {}, .line = u"head"_s, .refused = u"Nothing is selected"_s},
            Attempt{.picks = {gem},
                    .line = u"head 13"_s,
                    .refused = u"A head takes 3 to 12 prongs of 0.5 to 2 mm wire"_s},
            Attempt{.picks = {gem},
                    .line = u"head 4 0.3"_s,
                    .refused = u"A head takes 3 to 12 prongs of 0.5 to 2 mm wire"_s},
            Attempt{
                .picks = {gem, square},
                .line = u"head 3"_s,
                .refused = u"'Princess Diamond' takes 4 prongs at least, one on each corner"_s}};
        for (const Attempt& attempt : attempts) {
            bench.select(attempt.picks);
            bench.type(attempt.line);
            QVERIFY(!bench.document.busy());
            QCOMPARE(bench.last_logged(), attempt.refused);
            QCOMPARE(bench.objects().size(), count);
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
