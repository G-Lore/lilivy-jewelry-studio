// SPDX-License-Identifier: GPL-3.0-or-later
// The settings track's end-to-end check (m3b, plan §Verification),
// headless, in a main window of its own: a shank cast in 18k white gold, a
// centre stone clicked onto its top and set in a prong head united with
// it, a pavé on its side, the centre's seat cut; Properties gives each
// gem's carat and the shank's weight; every step undoes and redoes. Apart
// from main_window, so that CTest runs the two side by side under
// Valgrind.
#include <QLocale>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QTest>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/layer_colours.hpp"
#include "lilivy/ui/main_window.hpp"
#include "suites.hpp"
#include "wait_for_job.hpp"
#include "window_steps.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

constexpr core::ObjectRole kWhiteGold{core::Metal{.alloy = core::Alloy::Gold18kWhite}};

class SettingsEndToEndTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    // Every test starts from the default settings (all ui tests share one
    // file).
    void init() { QSettings{}.clear(); }

    void shank_head_pave_and_seats() {
        DocumentController document;
        MainWindow window(document);
        auto* found = window.findChild<CommandPanel*>();
        QVERIFY(found != nullptr);
        const CommandPanel& panel = *found;
        const auto objects = [&document] { return document.document().model().objects(); };
        const auto named = [&objects](const std::string& name) -> const geometry::Object& {
            const auto all = objects();
            const auto at = std::ranges::find(all, name, &geometry::Object::name);
            if (at == all.end()) {
                qFatal("No object is named %s", name.c_str());
                std::unreachable();
            }
            return *at;
        };
        const auto gems = [&objects] {
            std::vector<geometry::ObjectId> ids;
            for (const geometry::Object& object : objects()) {
                if (std::holds_alternative<core::Gem>(object.role)) {
                    ids.push_back(object.id);
                }
            }
            return ids;
        };

        // A US 7 flat shank, 4 mm wide and 1.6 mm thick: its top 10.3 mm
        // above the finger's axis, along Y.
        type_line(panel, u"ring shank us 7 flat 4 1.6"_s);
        QCOMPARE(objects().size(), 1U);
        const core::LayerId shank_layer = objects().front().layer;
        document.set_selection(std::array{objects().front().id});
        type_line(panel, u"metal 18k-white"_s);
        QCOMPARE(last_logged(panel), u"1 object is now 18k white gold"_s);

        type_line(panel, u"gem round 1.5"_s);
        QVERIFY(panel.waiting());
        QVERIFY(found->take_click(click_from_above(0.0F, 0.0F)));
        type_line(panel, QString{});
        QCOMPARE(last_logged(panel), u"Finished: 1 placed"_s);
        QCOMPARE(gems().size(), 1U);
        const geometry::ObjectId centre = gems().front();

        document.set_selection(std::array{centre});
        type_line(panel, u"head 4"_s);
        QVERIFY(wait_for_job(document));
        QVERIFY2(last_logged(panel).startsWith(u"Added "_s), qPrintable(last_logged(panel)));
        const geometry::ObjectId head = objects().back().id;
        document.set_selection(std::array{head, named("Shank").id});
        type_line(panel, u"union"_s);
        QVERIFY(wait_for_job(document));
        QCOMPARE(objects().size(), 2U);  // The shank with its head, and the centre.
        QVERIFY(named("Shank").role == kWhiteGold);
        QVERIFY(named("Shank").layer == shank_layer);

        // A region on the shank's side, square to X: room for one row of
        // two 1 mm stones along the finger.
        type_line(panel,
                  u"polyline 12,-1.3,-0.8 12,1.3,-0.8 12,1.3,0.8 12,-1.3,0.8 12,-1.3,-0.8"_s);
        const geometry::ObjectId region = objects().back().id;
        document.set_selection(std::array{named("Shank").id, region});
        type_line(panel, u"pave round 1.0 0.15"_s);
        QVERIFY(wait_for_job(document));
        QVERIFY2(last_logged(panel).startsWith(u"Set 2 stones in 'Shank', 0 dropped"_s),
                 qPrintable(last_logged(panel)));
        QCOMPARE(gems().size(), 3U);
        QVERIFY(named("Shank").role == kWhiteGold);
        QVERIFY(named("Shank").layer == shank_layer);

        document.set_selection(std::array{named("Shank").id, centre});
        type_line(panel, u"cut gems"_s);
        QVERIFY(wait_for_job(document));
        QCOMPARE(last_logged(panel), u"Cut 1 seat"_s);
        QCOMPARE(geometry::solid_count(named("Shank").shape), 1U);

        const QLocale locale;
        for (const geometry::ObjectId gem : gems()) {
            document.set_selection(std::array{gem});
            const auto& stone =
                std::get<core::Gem>(document.document().model().object(gem)->get().role);
            QCOMPARE(properties_text(window, u"properties_carat"_s),
                     u"%1 ct"_s.arg(locale.toString(core::estimate_carat(stone).value(), 'f', 3)));
        }
        document.set_selection(std::array{named("Shank").id});
        QCOMPARE(properties_text(window, u"properties_weight"_s),
                 u"%1 g"_s.arg(weight_of(named("Shank").shape, core::Alloy::Gold18kWhite)));

        // Every step: the shank, its metal, the centre, the head, the
        // union, the region, the pavé and the seat.
        const auto made = named_roles(document);
        const std::size_t layers = document.document().layers().layers().size();
        int steps = 0;
        while (document.document().can_undo()) {
            document.undo();
            ++steps;
        }
        QCOMPARE(steps, 8);
        QVERIFY(objects().empty());
        while (document.document().can_redo()) {
            document.redo();
        }
        QVERIFY(named_roles(document) == made);
        QCOMPARE(document.document().layers().layers().size(), layers);
        QVERIFY(document.document().layers().id_of(kGemsLayer).has_value());
    }
};

}  // namespace

int run_settings_end_to_end_tests(int argc, char** argv) {
    SettingsEndToEndTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "settings_end_to_end_test.moc"
