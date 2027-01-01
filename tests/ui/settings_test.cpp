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

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include "command_panel_internal.hpp"
#include "lilivy/core/alloy.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pave.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/spacing.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/interrupt.hpp"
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

    // A gem that does not touch the metal has no seat in it, and the log says
    // which (#125).
    void cut_gems_names_the_gems_with_no_seat() {
        Bench bench;
        const geometry::ObjectId plate = bench.plate();
        const geometry::ObjectId set = bench.round_gem({.x = 5.0, .y = 5.0, .z = 2.0});
        const geometry::ObjectId above = bench.round_gem({.x = 15.0, .y = 15.0, .z = 12.0});
        const QString name = QString::fromStdString(bench.object(above).name);
        bench.select(std::array{plate, set, above});
        bench.type(u"cut gems"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(bench.last_logged(),
                 u"Cut 1 seat. '%1' does not touch 'Box' and has no seat"_s.arg(name));
        const geometry::ObjectId cut = bench.objects().back().id;

        std::vector<geometry::ObjectId> picked{cut,
                                               bench.round_gem({.x = 15.0, .y = 5.0, .z = 2.0})};
        picked.push_back(above);
        for (int more = 0; more < 3; ++more) {
            picked.push_back(bench.round_gem({.x = 5.0 * more, .y = 15.0, .z = 12.0}));
        }
        bench.select(picked);
        bench.type(u"cut gems"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(
            bench.last_logged(),
            u"Cut 1 seat. 4 gems do not touch 'Box' and have no seat: %1, %1, %1 and 1 more"_s.arg(
                name));
    }

    // #222: seats that leave metal too thin to make are cut all the same, and
    // the log says so, and how far to move the stones. A 2 mm round's seat is
    // 1.0512 mm across its middle to its wall.
    void cut_gems_tells_of_metal_too_thin_data() {
        QTest::addColumn<double>("first");
        QTest::addColumn<double>("second");
        QTest::addColumn<QString>("logged");
        QTest::newRow("between seats")
            << 5.0 << 7.112
            << u"Cut 2 seats. The metal between two seats is thinner than 0.025 mm, too thin to "
               "make: set the stones at least 0.02 mm further apart"_s;
        QTest::newRow("at a side")
            << 1.06 << 10.0
            << u"Cut 2 seats. The metal between a seat and a side of 'Box' is thinner than 0.025 "
               "mm, too thin to make: move the stone at least 0.02 mm away from it"_s;
        QTest::newRow("moved as told") << 5.0 << 7.132 << u"Cut 2 seats"_s;
        QTest::newRow("into each other") << 5.0 << 7.05 << u"Cut 2 seats"_s;
    }
    void cut_gems_tells_of_metal_too_thin() {
        QFETCH(const double, first);
        QFETCH(const double, second);
        QFETCH(const QString, logged);
        Bench bench;
        const geometry::ObjectId plate = bench.plate();
        const geometry::ObjectId one = bench.round_gem({.x = first, .y = 10.0, .z = 2.0});
        const geometry::ObjectId other = bench.round_gem({.x = second, .y = 10.0, .z = 2.0});
        bench.select(std::array{plate, one, other});
        bench.type(u"cut gems"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(bench.last_logged(), logged);
        QVERIFY(bench.volume(bench.objects().back().id) < 800.0 - 1.0);
    }

    // `pave` tells it too: 1 mm rounds 0.11 mm apart on a flat plate leave
    // walls of 0.009 mm. At 0.15 mm it has nothing to say.
    void pave_tells_of_metal_too_thin() {
        const QString thin =
            u". The metal between two seats is thinner than 0.025 mm, too thin to make: set the "
            "stones at least 0.02 mm further apart"_s;
        for (const auto& [gap, told] : {std::pair{u"0.11"_s, true}, std::pair{u"0.15"_s, false}}) {
            Bench bench;
            const geometry::ObjectId plate = bench.plate();
            bench.type(u"circle 10,10,5 1.4"_s);
            bench.select(std::array{plate, bench.last_added()});
            bench.type(u"pave round 1.0 %1"_s.arg(gap));
            QVERIFY(wait_for_job(bench.document));
            const QString logged = bench.last_logged();
            QVERIFY2(logged.startsWith(u"Set 3 stones in 'Box', 0 dropped"_s), qPrintable(logged));
            QVERIFY2(logged.endsWith(thin) == told, qPrintable(logged));
        }
    }

    // The seats stand even if the metal beside them cannot be measured: the
    // line says that it was not, rather than nothing. Here the metal is a
    // curve, which has none.
    void metal_that_cannot_be_measured_is_told() {
        const auto curve =
            geometry::make_line({.x = 0.0, .y = 0.0, .z = 0.0}, {.x = 1.0, .y = 0.0, .z = 0.0});
        QVERIFY(curve.has_value());
        const auto line = detail::with_thin_metal(u"Cut 1 seat"_s, *curve, u"Line"_s, {},
                                                  geometry::Interrupt::never());
        QVERIFY(line.has_value());
        QCOMPARE(*line,
                 u"Cut 1 seat. How thin the metal beside the seats is could not be measured"_s);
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

    // `halo 0.8` about a 1.5 mm stone sets eight 0.8 mm stones round it and
    // their frame, in one job and one undo step: the stones on a Gems layer
    // and the frame on a Settings layer, both made with them, each once.
    // The centre stays as it was.
    void halo_sets_eight_stones_and_a_frame_in_one_step() {
        Bench bench;
        const std::size_t layers = bench.document.document().layers().layers().size();
        const geometry::ObjectId centre = bench.round_gem({.x = 0.0, .y = 0.0, .z = 0.0}, 1.5);

        bench.select(std::array{centre});
        bench.type(u"halo 0.8"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(bench.last_logged(), u"Added a halo of 8 stones about 'Round Diamond'"_s);
        QCOMPARE(bench.objects().size(), 10U);
        const core::LayerTable& table = bench.document.document().layers();
        const auto gems_layer = table.id_of(kGemsLayer);
        const auto settings = table.id_of(kSettingsLayer);
        QVERIFY(gems_layer.has_value() && settings.has_value());
        QCOMPARE(table.layers().size(), layers + 2);
        std::size_t stones = 0;
        for (const geometry::Object& made : bench.objects().subspan(1)) {
            if (const auto* gem = std::get_if<core::Gem>(&made.role)) {
                ++stones;
                QVERIFY(made.layer == *gems_layer);
                QCOMPARE(gem->size().length().value(), 0.8);
                QVERIFY(!made.mesh.triangles.empty());
            } else {
                QCOMPARE(made.name, "Halo — Round Diamond");
                QVERIFY(made.layer == *settings);
                QVERIFY(made.role == core::ObjectRole{core::Plain{}});
                QVERIFY(geometry::is_solids(made.shape));
                QVERIFY(!made.mesh.triangles.empty());
            }
        }
        QCOMPARE(stones, 8U);
        QCOMPARE(bench.object(centre).revision, 0U);

        bench.type(u"undo"_s);
        QCOMPARE(bench.objects().size(), 1U);
        QVERIFY(!bench.document.document().layers().id_of(kGemsLayer).has_value());
        QVERIFY(!bench.document.document().layers().id_of(kSettingsLayer).has_value());
        bench.type(u"redo"_s);
        QCOMPARE(bench.objects().size(), 10U);
        QCOMPARE(bench.document.document().layers().layers().size(), layers + 2);
    }

    // The prongs of a head on the same centre stand where the stones of a halo at
    // the usual gap go: told, and both are kept (#137). With no head, and beside
    // a solid elsewhere, there is nothing to say.
    void halo_tells_of_a_head_its_stones_run_into() {
        for (const bool headed : {true, false}) {
            Bench bench;
            const geometry::ObjectId centre = bench.round_gem({.x = 0.0, .y = 0.0, .z = 0.0}, 3.0);
            QString head = u"Head"_s;
            if (headed) {
                bench.select(std::array{centre});
                bench.type(u"head"_s);
                QVERIFY(wait_for_job(bench.document));
                head = QString::fromStdString(bench.objects().back().name);
            }
            bench.type(u"box 1 1 1"_s);
            const std::size_t before = bench.objects().size();
            bench.select(std::array{centre});
            bench.type(u"halo 1.0"_s);
            QVERIFY(wait_for_job(bench.document));
            QVERIFY2(bench.objects().size() > before, qPrintable(bench.last_logged()));
            const QString logged = bench.last_logged();
            QVERIFY2(logged.startsWith(u"Added a halo of "_s), qPrintable(logged));
            QVERIFY2(logged.contains(u"Its stones run into '%1': "_s.arg(head)) == headed,
                     qPrintable(logged));
            QVERIFY2(!logged.contains(u"Box"_s), qPrintable(logged));
        }
    }

    // A plate that only the pavilions of a halo's stones go into, or only their
    // crowns, is told of too: their girdles are clear of it. Further off, neither
    // is in it. The stones are 1 mm across: 0.43 mm deep, their tables 0.15 mm up.
    void halo_tells_of_metal_above_and_below_its_stones_girdles() {
        for (const auto& [height, told] : {std::pair{2.1, true}, std::pair{2.6, false},
                                           std::pair{-0.1, true}, std::pair{-0.3, false}}) {
            Bench bench;
            bench.type(u"box 20 20 2"_s);
            const QString plate = QString::fromStdString(bench.objects().back().name);
            const geometry::ObjectId centre =
                bench.round_gem({.x = 10.0, .y = 10.0, .z = height}, 3.0);
            bench.select(std::array{centre});
            bench.type(u"halo 1.0"_s);
            QVERIFY(wait_for_job(bench.document));
            const QString logged = bench.last_logged();
            QVERIFY2(logged.startsWith(u"Added a halo of "_s), qPrintable(logged));
            QVERIFY2(logged.contains(u"Its stones run into '%1': "_s.arg(plate)) == told,
                     qPrintable(QString::number(height) + u": "_s + logged));
        }
    }

    // `halo` takes one gem, and a size and a gap it can make a ring of:
    // anything else is refused, naming what, and nothing starts.
    void halo_refuses_what_it_cannot_set() {
        Bench bench;
        const geometry::ObjectId gem = bench.round_gem({.x = 0.0, .y = 0.0, .z = 0.0}, 1.5);
        const geometry::ObjectId other = bench.round_gem({.x = 10.0, .y = 0.0, .z = 0.0}, 1.5);
        const geometry::ObjectId tiny = bench.round_gem({.x = 20.0, .y = 0.0, .z = 0.0}, 0.5);
        bench.type(u"sphere 15,15 1"_s);
        const geometry::ObjectId sphere = bench.last_added();
        const std::size_t count = bench.objects().size();

        struct Attempt {
            std::vector<geometry::ObjectId> picks;
            QString line;
            QString refused;
        };
        const std::array attempts{
            Attempt{.picks = {gem, other},
                    .line = u"halo 0.8"_s,
                    .refused = u"Select the one gem to set a halo about: 2 objects are selected"_s},
            Attempt{.picks = {sphere},
                    .line = u"halo 0.8"_s,
                    .refused = u"'Sphere' is not a gem: select the gem to set a halo about"_s},
            Attempt{.picks = {gem},
                    .line = u"halo 0.3"_s,
                    .refused = u"A halo stone is 0.5 to 5 mm across"_s},
            Attempt{.picks = {gem},
                    .line = u"halo 0.8 2.5"_s,
                    .refused = u"A halo's gap is 0 to 2 mm"_s},
            Attempt{.picks = {gem},
                    .line = u"halo 1 0.8"_s,
                    .refused = u"Stones of 1 mm about 'Round Diamond' come further apart than "
                               u"their 0.6 mm prongs can hold: type a gap under 0.6 mm, or another "
                               u"stone size"_s},
            Attempt{.picks = {tiny},
                    .line = u"halo 5 0"_s,
                    .refused = u"No ring of 3 stones of 5 mm fits about 'Round Diamond'"_s}};
        for (const Attempt& attempt : attempts) {
            bench.select(attempt.picks);
            bench.type(attempt.line);
            QVERIFY(!bench.document.busy());
            QCOMPARE(bench.last_logged(), attempt.refused);
            QCOMPARE(bench.objects().size(), count);
        }
    }

    // #97: three 1.5 mm stones along a 6.4 mm arc lying on a cylinder's
    // side, sunk 0.5 mm, in one job and one undo step: each on the Gems
    // layer, its table facing straight out from the axis, its girdle on the
    // arc's height, and the girdles no nearer than the gap typed. Sunk, the
    // centres draw in to a 9.5 mm radius: spaced as on the arc, the girdles
    // came 0.22 mm apart, and the row is spaced wider. A fourth would not fit.
    void gems_along_sets_a_row_on_a_cylinder() {
        Bench bench;
        bench.type(u"cylinder 0,0,0 0,0,1 10 4"_s);
        const geometry::ObjectId cylinder = bench.last_added();
        bench.type(u"arc 10,0,2 9.8,1.989974874,2 8,6,2"_s);
        const geometry::ObjectId arc = bench.last_added();

        bench.select(std::array{cylinder, arc});
        bench.type(u"gems along round 1.5 0.3 diamond 0.5"_s);
        QVERIFY(wait_for_job(bench.document));
        const QString logged = bench.last_logged();
        QVERIFY2(logged.startsWith(u"Added 3 gems along 'Arc', neighbouring girdles "_s),
                 qPrintable(logged));
        QCOMPARE(bench.objects().size(), 5U);
        const auto gems_layer = bench.document.document().layers().id_of(kGemsLayer);
        QVERIFY(gems_layer.has_value());
        std::vector<core::Gem> gems;
        for (const geometry::Object& stone : bench.objects().subspan(2)) {
            QCOMPARE(stone.name, "Round 1.50 mm Diamond");
            QVERIFY(stone.layer == *gems_layer);
            const auto* gem = std::get_if<core::Gem>(&stone.role);
            QVERIFY(gem != nullptr);
            const core::Frame& frame = gem->frame();
            const double radius = std::hypot(frame.origin().x, frame.origin().y);
            QVERIFY2(std::abs(radius - 9.5) < 1e-6, qPrintable(QString::number(radius)));
            QVERIFY(std::abs(frame.origin().z - 2.0) < 1e-6);
            QVERIFY(std::abs(frame.z().x - (frame.origin().x / radius)) < 1e-6);
            QVERIFY(std::abs(frame.z().y - (frame.origin().y / radius)) < 1e-6);
            QVERIFY(std::abs(frame.z().z) < 1e-6);
            // Its length along the arc, which runs round the axis.
            QVERIFY(std::abs(frame.x().z) < 1e-6);
            gems.push_back(*gem);
        }
        for (std::size_t index = 1; index < gems.size(); ++index) {
            const double gap = core::girdle_gap(gems[index - 1], gems[index]).value();
            // Within the 5 µm a round girdle's 64 sides stand off its circle.
            QVERIFY2(gap >= 0.3 - 0.005, qPrintable(QString::number(gap)));
        }

        bench.type(u"undo"_s);
        QCOMPARE(bench.objects().size(), 2U);
        QVERIFY(!bench.document.document().layers().id_of(kGemsLayer).has_value());
    }

    // A surface that is no solid's has no outside: each stone faces the
    // side its curve lies on, here a curve 0.5 mm off either face of a
    // flat sheet standing in the XZ plane.
    void gems_along_a_sheet_face_the_curve() {
        Bench bench;
        bench.type(u"line 0,0,0 10,0,0"_s);
        const geometry::ObjectId base = bench.last_added();
        bench.select(std::array{base});
        bench.type(u"extrude 0,0,10"_s);
        const geometry::ObjectId sheet = bench.last_added();
        QVERIFY(!geometry::is_solids(bench.object(sheet).shape));

        for (const double side : {0.5, -0.5}) {
            bench.type(u"line 4,%1,5 6,%1,5"_s.arg(side));
            const geometry::ObjectId curve = bench.last_added();
            bench.select(std::array{sheet, curve});
            bench.type(u"gems along round 1.5 0.3"_s);
            QVERIFY(wait_for_job(bench.document));
            QCOMPARE(bench.last_logged(), u"Added 1 gem along 'Line'"_s);
            const auto* gem = std::get_if<core::Gem>(&bench.objects().back().role);
            QVERIFY(gem != nullptr);
            QVERIFY(std::abs(gem->frame().origin().y) < 1e-6);
            QVERIFY2(std::abs(gem->frame().z().y - std::copysign(1.0, side)) < 1e-6,
                     qPrintable(QString::number(gem->frame().z().y)));
        }
    }

    // A row faces one side, the side the curve lies on as a whole: a curve
    // that crosses the sheet, 10 µm on one face at the first stone and on
    // the other at the second, does not turn its stones back to back.
    void gems_along_a_sheet_face_one_side() {
        Bench bench;
        bench.type(u"line 0,0,0 10,0,0"_s);
        const geometry::ObjectId base = bench.last_added();
        bench.select(std::array{base});
        bench.type(u"extrude 0,0,10"_s);
        const geometry::ObjectId sheet = bench.last_added();
        bench.type(u"polyline 4,0.01,5 5.5,0.01,5 5.8,-0.01,5 7.5,-0.01,5"_s);
        const geometry::ObjectId crossing = bench.last_added();

        bench.select(std::array{sheet, crossing});
        bench.type(u"gems along round 1.5 0.3"_s);
        QVERIFY(wait_for_job(bench.document));
        const QString logged = bench.last_logged();
        QVERIFY2(logged.startsWith(u"Added 2 gems along 'Polyline'"_s), qPrintable(logged));
        const auto* first = std::get_if<core::Gem>(&bench.objects()[3].role);
        const auto* second = std::get_if<core::Gem>(&bench.objects()[4].role);
        QVERIFY(first != nullptr && second != nullptr);
        QVERIFY(std::abs(std::abs(first->frame().z().y) - 1.0) < 1e-6);
        QVERIFY2(std::abs(first->frame().z().y - second->frame().z().y) < 1e-6,
                 qPrintable(QString::number(second->frame().z().y)));
    }

    // Nor does a fold sharper than a right angle: a row over the ridge of a
    // roof faces out of it on both sides (#134).
    void gems_along_a_folded_sheet_face_out() {
        Bench bench;
        bench.type(u"polyline 0,0,0 2,5,0 4,0,0"_s);
        const geometry::ObjectId outline = bench.last_added();
        bench.select(std::array{outline});
        bench.type(u"extrude 0,0,10"_s);
        const geometry::ObjectId roof = bench.last_added();
        QVERIFY(!geometry::is_solids(bench.object(roof).shape));
        bench.type(u"polyline -0.8,0,5 2,6.8,5 4.8,0,5"_s);
        const geometry::ObjectId over = bench.last_added();
        bench.select(std::array{roof, over});
        bench.type(u"gems along round 1.5 0.3"_s);
        QVERIFY(wait_for_job(bench.document));
        QVERIFY2(bench.last_logged().startsWith(u"Added "_s), qPrintable(bench.last_logged()));
        int left = 0;
        int right = 0;
        for (const geometry::Object& object : bench.objects()) {
            if (const auto* gem = std::get_if<core::Gem>(&object.role)) {
                const core::Frame& frame = gem->frame();
                const bool on_the_left = frame.origin().x < 2.0;
                (on_the_left ? left : right) += 1;
                QVERIFY2(
                    on_the_left ? frame.z().x < 0.0 : frame.z().x > 0.0,
                    qPrintable(u"at x %1, facing %2"_s.arg(frame.origin().x).arg(frame.z().x)));
            }
        }
        QVERIFY(left > 1 && right > 1);
    }

    // Round a loop the gaps are even, so spacing the row a little wider
    // gives the same row until a stone is dropped. Six stones round a
    // 2.06 mm cylinder, sunk 0.475 mm, draw in under the gap: the row
    // takes one stone fewer at once, rather than trying the same six
    // eight times and refusing.
    void gems_along_a_loop_drops_a_stone_to_keep_the_gap() {
        Bench bench;
        bench.type(u"cylinder 0,0,0 0,0,1 2.06 4"_s);
        const geometry::ObjectId cylinder = bench.last_added();
        bench.type(u"circle 0,0,2 2.06"_s);
        const geometry::ObjectId ring = bench.last_added();

        bench.select(std::array{cylinder, ring});
        bench.type(u"gems along round 1.5 0.3 diamond 0.475"_s);
        QVERIFY(wait_for_job(bench.document));
        const QString logged = bench.last_logged();
        QVERIFY2(logged.startsWith(u"Added 5 gems along 'Circle', neighbouring girdles "_s),
                 qPrintable(logged));
        std::vector<core::Gem> gems;
        for (const geometry::Object& stone : bench.objects().subspan(2)) {
            const auto* gem = std::get_if<core::Gem>(&stone.role);
            QVERIFY(gem != nullptr);
            gems.push_back(*gem);
        }
        QCOMPARE(gems.size(), 5U);
        for (std::size_t index = 0; index < gems.size(); ++index) {
            const double gap =
                core::girdle_gap(gems[index], gems[(index + 1) % gems.size()]).value();
            QVERIFY2(gap >= 0.3 - 0.005, qPrintable(QString::number(gap)));
        }
    }

    // On a curved sheet the side is the curve's on average, not summed: a
    // stone's place on a chord between the curve's samples sags off the
    // surface toward its hollow, by 0.6 µm on a 0.5 mm radius, and four
    // such sags summed passed the 1 µm a side needs and turned the row in.
    // On this open half-pipe of 300°, with the curve lying in it, the
    // stones face out from the axis, away from the curve's middle.
    void gems_along_a_curved_sheet_faces_out() {
        Bench bench;
        bench.type(u"arc -0.4330127,0.25,0 0.5,0,0 -0.4330127,-0.25,0"_s);
        const geometry::ObjectId base = bench.last_added();
        bench.select(std::array{base});
        bench.type(u"extrude 0,0,2"_s);
        const geometry::ObjectId sheet = bench.last_added();
        QVERIFY(!geometry::is_solids(bench.object(sheet).shape));
        bench.type(u"arc -0.4330127,0.25,1 0.5,0,1 -0.4330127,-0.25,1"_s);
        const geometry::ObjectId curve = bench.last_added();

        bench.select(std::array{sheet, curve});
        bench.type(u"gems along round 0.6 0.1"_s);
        QVERIFY(wait_for_job(bench.document));
        const QString logged = bench.last_logged();
        QVERIFY2(logged.startsWith(u"Added "_s), qPrintable(logged));
        QVERIFY(bench.objects().size() >= 5U);  // Two stones at least.
        for (const geometry::Object& stone : bench.objects().subspan(3)) {
            const auto* gem = std::get_if<core::Gem>(&stone.role);
            QVERIFY(gem != nullptr);
            const core::Frame& frame = gem->frame();
            const double radius = std::hypot(frame.origin().x, frame.origin().y);
            QVERIFY2(std::abs(frame.z().x - (frame.origin().x / radius)) < 1e-6 &&
                         std::abs(frame.z().y - (frame.origin().y / radius)) < 1e-6,
                     qPrintable(u"%1 %2"_s.arg(frame.z().x).arg(frame.z().y)));
        }
    }

    // `gems along` takes the object first and the curve second, a gap of
    // 0 or more, and a curve long enough for a stone: anything else is
    // refused, naming what, and adds nothing. `gem` is still `gem`.
    void gems_along_refuses_what_it_cannot_set() {
        Bench bench;
        bench.type(u"cylinder 0,0,0 0,0,1 10 4"_s);
        const geometry::ObjectId cylinder = bench.last_added();
        bench.type(u"box 1 1 1"_s);
        const geometry::ObjectId box = bench.last_added();
        bench.type(u"arc 10,0,2 9.8,1.989974874,2 8,6,2"_s);
        const geometry::ObjectId arc = bench.last_added();
        bench.type(u"line 10,0,1 10,0,2"_s);
        const geometry::ObjectId short_line = bench.last_added();
        const std::size_t count = bench.objects().size();

        struct Attempt {
            std::vector<geometry::ObjectId> picks;
            QString line;
            QString refused;
        };
        const std::array attempts{
            Attempt{.picks = {cylinder, box},
                    .line = u"gems along round 1.5 0.3"_s,
                    .refused = u"'Box' is not a curve: select the object to set the gems on "
                               "first, then the curve"_s},
            Attempt{.picks = {arc, cylinder},
                    .line = u"gems along round 1.5 0.3"_s,
                    .refused = u"'Arc' is a curve: select the object to set the gems on first, "
                               "then the curve"_s},
            Attempt{.picks = {cylinder},
                    .line = u"gems along round 1.5 0.3"_s,
                    .refused = u"Select the object to set the gems on, then the curve: 1 object "
                               "is selected"_s},
            Attempt{.picks = {cylinder, arc},
                    .line = u"gems along round 1.5 -0.1"_s,
                    .refused = u"The gap between the girdles is 0 mm or more"_s}};
        for (const Attempt& attempt : attempts) {
            bench.select(attempt.picks);
            bench.type(attempt.line);
            QVERIFY(!bench.document.busy());
            QCOMPARE(bench.last_logged(), attempt.refused);
            QCOMPARE(bench.objects().size(), count);
        }

        // Refused by the job, before any gem is made: no stone fits.
        bench.select(std::array{cylinder, short_line});
        bench.type(u"gems along round 1.5 0.3"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(bench.last_logged(),
                 u"No Round 1.50 mm Diamond fits along 'Line' with a 0.3 mm gap"_s);
        QCOMPARE(bench.objects().size(), count);

        bench.select({});
        bench.type(u"gem round 1.5"_s);
        QCOMPARE(bench.last_logged(), u"Point on surface; Enter or Esc to finish:"_s);
        bench.type(u""_s);
    }

    // #139: 1 mm stones 0.15 mm apart over a round region on the side of a
    // 10 mm sterling cylinder, in one job and one undo step. The region,
    // 3.8 mm across, holds the hexagon of seven and no more; set on the
    // curve and sunk, the stones come nearer than laid out, and are laid
    // out wider until every girdle keeps the gap. Each sits on the surface,
    // its girdle the stone's crown below it, its table facing out from the
    // axis; the beads between them are united with the metal, which stays
    // one solid, its name, layer and metal kept.
    void pave_sets_seven_stones_on_a_cylinder() {
        Bench bench;
        bench.on_layer(u"Shank"_s);
        bench.type(u"cylinder 0,0,0 0,0,1 10 4"_s);
        const geometry::ObjectId cylinder = bench.last_added();
        bench.select(std::array{cylinder});
        bench.type(u"metal sterling-925"_s);
        const core::LayerId shank_layer = bench.object(cylinder).layer;
        const double whole = bench.volume(cylinder);
        const geometry::ObjectId region = round_region(bench, 12.0, 0.0, 1.9);

        bench.select(std::array{cylinder, region});
        bench.type(u"pave round 1.0 0.15"_s);
        QVERIFY(wait_for_job(bench.document));
        const QString logged = bench.last_logged();
        QVERIFY2(
            logged.startsWith(u"Set 7 stones in 'Cylinder', 0 dropped, neighbouring girdles "_s),
            qPrintable(logged));
        QCOMPARE(bench.objects().size(), 9U);  // The region, the result, the stones.
        const geometry::Object& paved = bench.objects()[1];
        QCOMPARE(paved.name, "Cylinder");
        QVERIFY(paved.layer == shank_layer);
        QVERIFY(paved.role == kSilver);
        QCOMPARE(geometry::solid_count(paved.shape), 1U);
        QVERIFY(geometry::volume(paved.shape).value_or(whole) != whole);
        // The beads stand above the surface, which nothing else does.
        double outermost = 0.0;
        for (const core::Point3& point : paved.mesh.positions) {
            outermost = std::max(outermost, std::hypot(point.x, point.y));
        }
        QVERIFY2(outermost > 10.1, qPrintable(QString::number(outermost)));

        const auto gems_layer = bench.document.document().layers().id_of(kGemsLayer);
        QVERIFY(gems_layer.has_value());
        const double depth = pave_depth(1.0, 0.15);
        std::vector<core::Gem> gems;
        for (const geometry::Object& stone : bench.objects().subspan(2)) {
            QCOMPARE(stone.name, "Round 1.00 mm Diamond");
            QVERIFY(stone.layer == *gems_layer);
            const auto* gem = std::get_if<core::Gem>(&stone.role);
            QVERIFY(gem != nullptr);
            const core::Frame& frame = gem->frame();
            const double radius = std::hypot(frame.origin().x, frame.origin().y);
            QVERIFY2(std::abs((10.0 - radius) - depth) < 1e-6,
                     qPrintable(u"%1 below, not %2"_s.arg(10.0 - radius).arg(depth)));
            QVERIFY(std::abs(frame.z().x - (frame.origin().x / radius)) < 1e-6);
            QVERIFY(std::abs(frame.z().y - (frame.origin().y / radius)) < 1e-6);
            QVERIFY(std::abs(frame.z().z) < 1e-6);
            gems.push_back(*gem);
        }
        for (std::size_t first = 0; first < gems.size(); ++first) {
            for (std::size_t second = first + 1; second < gems.size(); ++second) {
                const double gap = core::girdle_gap(gems[first], gems[second]).value();
                QVERIFY2(gap >= 0.15 - 0.005, qPrintable(QString::number(gap)));
            }
        }

        bench.type(u"undo"_s);
        QCOMPARE(bench.objects().size(), 2U);
        QCOMPARE(bench.volume(cylinder), whole);
        QVERIFY(!bench.document.document().layers().id_of(kGemsLayer).has_value());
    }

    void pave_sets_stones_on_a_ring_data() {
        QTest::addColumn<QString>("ring");
        QTest::addColumn<QString>("region");
        QTest::addColumn<double>("taken");
        // What counting 12 million points gives, with no kernel.
        QTest::newRow("wide") << u"ring shank us 7 comfort 5 2"_s << u"circle 0,0,15 1.4"_s
                              << 1.506;
        QTest::newRow("off its top")
            << u"ring shank us 7 comfort 4 1.8"_s << u"circle -2.3,0.4,15 1.6"_s << 1.4965;
    }

    // #221: three 1 mm stones on the outside of a ring: three seats, 0.55 mm³
    // each, less the beads between them. On the wide one half of what they
    // take was missing, and the pavé was set all the same. Off the top of
    // the other, beads united within the modeling tolerance take the ring
    // with them.
    void pave_sets_stones_on_a_ring() {
        QFETCH(const QString, ring);
        QFETCH(const QString, region);
        QFETCH(const double, taken);
        Bench bench;
        bench.type(ring);
        const geometry::ObjectId shank = bench.last_added();
        const double whole = bench.volume(shank);
        bench.type(region);
        bench.select(std::array{shank, bench.last_added()});
        bench.type(u"pave round 1.0 0.15"_s);
        QVERIFY(wait_for_job(bench.document));
        const QString logged = bench.last_logged();
        QVERIFY2(logged.startsWith(u"Set 3 stones in 'Shank', 0 dropped"_s), qPrintable(logged));
        const geometry::Shape& paved = bench.objects()[1].shape;
        QCOMPARE(geometry::solid_count(paved), 1U);
        const double lost = whole - geometry::volume(paved).value_or(0.0);
        QVERIFY2(std::abs(lost - taken) < 0.01, qPrintable(QString::number(lost)));
    }

    // A seat may cut the metal apart, as `cut gems` may: one 1 mm stone on
    // a bar 0.6 mm wide and 0.2 mm thick, its seat wider than the bar and
    // deeper. The pieces are counted after the seats, so a pavé with no
    // bead is not refused as one whose bead stands apart.
    void pave_counts_pieces_after_its_seats() {
        Bench bench;
        bench.type(u"box 6 0.6 0.2"_s);
        const geometry::ObjectId bar = bench.last_added();
        bench.type(u"circle 3,0.3,1 0.9"_s);
        const geometry::ObjectId region = bench.last_added();

        bench.select(std::array{bar, region});
        bench.type(u"pave round 1.0 0.15"_s);
        QVERIFY(wait_for_job(bench.document));
        const QString logged = bench.last_logged();
        QVERIFY2(logged.startsWith(u"Set 1 stone in 'Box'"_s), qPrintable(logged));
        QCOMPARE(bench.objects().size(), 3U);  // The region, the result, the stone.
        QCOMPARE(geometry::solid_count(bench.objects()[1].shape), 2U);
    }

    // `pave` takes a solid first and a flat closed curve second, a gap of
    // 0 to 2 mm and a stone of 0.5 to 5 mm: anything else is refused,
    // naming what, and changes nothing. A region no stone fits in, and one
    // over no part of the solid, are refused by the job.
    void pave_refuses_what_it_cannot_set() {
        Bench bench;
        bench.type(u"cylinder 0,0,0 0,0,1 10 4"_s);
        const geometry::ObjectId cylinder = bench.last_added();
        const geometry::ObjectId region = round_region(bench, 12.0, 0.0, 1.9);
        bench.type(u"line 12,0,0 12,0,4"_s);
        const geometry::ObjectId line = bench.last_added();
        const geometry::ObjectId gem = bench.round_gem({.x = 0.0, .y = 0.0, .z = 4.0});
        const std::size_t count = bench.objects().size();

        struct Attempt {
            std::vector<geometry::ObjectId> picks;
            QString line;
            QString refused;
        };
        const QString order =
            u"select the object to set the stones in first, then a flat closed curve that "
            "outlines the region"_s;
        const std::array attempts{
            Attempt{.picks = {cylinder, line},
                    .line = u"pave round 1.0 0.15"_s,
                    .refused = u"'Line' is not a flat closed curve: "_s + order},
            Attempt{.picks = {region, cylinder},
                    .line = u"pave round 1.0 0.15"_s,
                    .refused = u"'Circle' is not a solid: "_s + order},
            Attempt{.picks = {gem, region},
                    .line = u"pave round 1.0 0.15"_s,
                    .refused = u"'Round Diamond' is a gem: "_s + order},
            Attempt{.picks = {cylinder},
                    .line = u"pave round 1.0 0.15"_s,
                    .refused = u"Select the object to set the stones in, then the region: 1 "
                               "object is selected"_s},
            Attempt{.picks = {cylinder, region},
                    .line = u"pave round 1.0 2.5"_s,
                    .refused = u"The gap between the girdles is 0 to 2 mm"_s},
            Attempt{.picks = {cylinder, region},
                    .line = u"pave round 6 0.15"_s,
                    .refused = u"A pavé stone is 0.5 to 5 mm across"_s}};
        for (const Attempt& attempt : attempts) {
            bench.select(attempt.picks);
            bench.type(attempt.line);
            QVERIFY(!bench.document.busy());
            QCOMPARE(bench.last_logged(), attempt.refused);
            QCOMPARE(bench.objects().size(), count);
        }

        // Refused by the job: a region too small for a stone, and one beside
        // the cylinder rather than over it.
        const geometry::ObjectId small = round_region(bench, 12.0, 0.0, 0.6);
        bench.select(std::array{cylinder, small});
        bench.type(u"pave round 1.0 0.15"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(bench.last_logged(),
                 u"No Round 1.00 mm Diamond fits in 'Circle' with a 0.15 mm gap and margin"_s);
        const geometry::ObjectId beside = round_region(bench, 12.0, 20.0, 1.9);
        bench.select(std::array{cylinder, beside});
        bench.type(u"pave round 1.0 0.15"_s);
        QVERIFY(wait_for_job(bench.document));
        QCOMPARE(bench.last_logged(), u"'Circle' lies over no part of 'Cylinder'"_s);
        QCOMPARE(bench.objects().size(), count + 2);
    }

private:
    /// A circle of `radius` about (`x`, `y`, 2) standing in the plane square
    /// to X there: the outline of a region on the side of a cylinder about
    /// Z, as one would draw it from the Right view.
    static geometry::ObjectId round_region(Bench& bench, double x, double y, double radius) {
        bench.type(u"circle %1,%2,2 %3"_s.arg(x).arg(y).arg(radius));
        const geometry::ObjectId made = bench.last_added();
        bench.select(std::array{made});
        bench.type(u"rotate 90 %1,%2,2 0,1,0"_s.arg(x).arg(y));
        bench.select({});
        return made;
    }

    /// How far below the surface a pavé of round `stone` mm stones `gap` mm
    /// apart sinks each girdle: its crown's height.
    static double pave_depth(double stone, double gap) {
        const auto gem = core::Gem::make(core::Cut::RoundBrilliant,
                                         core::GemSize::diameter(core::Millimetres{stone}).value(),
                                         core::GemMaterial::Diamond, core::Frame::world())
                             .value();
        return core::PaveSpec::standard(gem, core::Millimetres{gap}).value().values().depth.value();
    }
};

}  // namespace

std::unique_ptr<QObject> make_settings_tests() { return std::make_unique<SettingsTest>(); }

}  // namespace lilivy::ui::test

#include "settings_test.moc"
