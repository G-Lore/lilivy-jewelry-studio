// SPDX-License-Identifier: GPL-3.0-or-later
// What a render shows: the studio's settings and their words, the pictures of
// a batch, and the objects of a document it is made of.
#include "lilivy/ui/render_order.hpp"

#include <QFile>
#include <QIODevice>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/render/scene.hpp"
#include "lilivy/ui/render_batch.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "suites.hpp"

namespace lilivy::ui::test {
namespace {

using namespace Qt::StringLiterals;

constexpr core::Millimetres kDeflection{0.1};
constexpr core::Alloy kFirstMetal = core::Alloy::Gold18kYellow;

void push(geometry::Document& document, geometry::Edit edit) {
    if (!document.push(std::move(edit))) {
        qFatal("The document refused an edit");
    }
}

/// Adds a cube of 1 mm in `role` to the current layer.
void add_cube(geometry::Document& document, core::BodyRole role = core::Plain{}) {
    constexpr core::Millimetres kSide{1.0};
    const auto box = geometry::make_box(kSide, kSide, kSide);
    auto add = geometry::Edit::add_object("Box", document.layers().current(), box.value(),
                                          kDeflection, role);
    push(document, std::move(add).value());
}

void add_gem(geometry::Document& document, core::Cut cut, core::GemMaterial material) {
    const auto gem = core::Gem::make(cut, core::GemSize::diameter(core::Millimetres{2.0}).value(),
                                     material, core::Frame::world());
    auto add =
        geometry::Edit::add_gem("Gem", document.layers().current(), gem.value(), kDeflection);
    push(document, std::move(add).value());
}

void add_line(geometry::Document& document) {
    const auto line = geometry::make_line({.x = 0, .y = 0, .z = 0}, {.x = 5, .y = 0, .z = 0});
    auto add =
        geometry::Edit::add_object("Line", document.layers().current(), line.value(), kDeflection);
    push(document, std::move(add).value());
}

/// The metal of the part at `place`; none if it is a gem.
std::optional<core::Alloy> metal_at(const RenderOrder& order, std::size_t place) {
    const auto* metal = std::get_if<render::MetalSurface>(&order.parts.at(place).surface);
    return metal == nullptr ? std::nullopt : std::optional{metal->alloy};
}

QStringList names_of(const std::vector<BatchPicture>& pictures) {
    QStringList names;
    std::ranges::transform(pictures, std::back_inserter(names), &BatchPicture::file);
    return names;
}

class RenderOrderTest final : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void init() { QSettings{}.clear(); }
    void cleanup() { QSettings{}.clear(); }

    // The settings ----------------------------------------------------------

    /// Every value the dock offers can be typed, sets its own choice and no
    /// other, and is kept as the word it was typed as. No word is offered for
    /// two choices, or could not be told apart on a line.
    void every_option_is_a_word_that_sets_its_choice() {
        for (const StudioChoice choice : kStudioChoices) {
            const std::vector<StudioOption> options = studio_options(choice);
            QVERIFY(options.size() >= 2);
            for (const StudioOption& option : options) {
                StudioSettings settings = default_studio_settings();
                const auto taken = take_word(settings, option.word.toUpper());
                QVERIFY2(taken.has_value(), qPrintable(taken.error_or(QString())));
                QVERIFY2(*taken == choice, qPrintable(option.word));
                QCOMPARE(studio_word(settings, choice), option.word);
                QVERIFY(!option.title.isEmpty());
                for (const StudioChoice other : kStudioChoices) {
                    if (other != choice) {
                        QCOMPARE(studio_word(settings, other),
                                 studio_word(default_studio_settings(), other));
                    }
                }
            }
        }
    }

    void a_word_that_names_nothing_sets_nothing_data() {
        QTest::addColumn<QString>("word");
        QTest::addColumn<QString>("reason");
        QTest::newRow("unknown") << u"shiny"_s << u"'shiny' is nothing a render can be told"_s;
        QTest::newRow("half a size") << u"800x"_s << u"'800x' is nothing a render can be told"_s;
        QTest::newRow("a negative size")
            << u"-800x600"_s << u"'-800x600' is nothing a render can be told"_s;
        QTest::newRow("too small") << u"2x2"_s << QString::fromStdString(size_refusal(2, 2));
        QTest::newRow("too large")
            << u"90000x90000"_s << QString::fromStdString(size_refusal(90'000, 90'000));
    }

    void a_word_that_names_nothing_sets_nothing() {
        QFETCH(const QString, word);
        QFETCH(const QString, reason);
        StudioSettings settings = default_studio_settings();
        const auto taken = take_word(settings, word);
        QVERIFY(!taken);
        QVERIFY2(taken.error().startsWith(reason), qPrintable(taken.error()));
        for (const StudioChoice choice : kStudioChoices) {
            QCOMPARE(studio_word(settings, choice), studio_word(default_studio_settings(), choice));
        }
    }

    void settings_return() {
        StudioSettings settings = default_studio_settings();
        const std::vector<std::pair<StudioChoice, QString>> words{
            {StudioChoice::View, u"front"_s},           {StudioChoice::Size, u"640x480"_s},
            {StudioChoice::Quality, u"final"_s},        {StudioChoice::Rig, u"dark-studio"_s},
            {StudioChoice::Backdrop, u"transparent"_s}, {StudioChoice::Finish, u"satin"_s},
            {StudioChoice::Metal, u"platinum-950"_s}};
        QCOMPARE(words.size(), kStudioChoices.size());
        for (const auto& [choice, word] : words) {
            QVERIFY(take_word(settings, word) == choice);
        }
        keep_studio_settings(settings);
        const StudioSettings kept = kept_studio_settings();
        for (const auto& [choice, word] : words) {
            QCOMPARE(studio_word(kept, choice), word);
        }
    }

    /// Of what is kept, what cannot be read gives way to the default, alone.
    void a_kept_word_that_cannot_be_read_is_the_default() {
        QSettings kept;
        kept.setValue(u"render/quality"_s, u"splendid"_s);
        kept.setValue(u"render/lighting"_s, u"final"_s);  // A word, of another choice.
        kept.setValue(u"render/finish"_s, u"satin"_s);
        const StudioSettings settings = kept_studio_settings();
        QCOMPARE(studio_word(settings, StudioChoice::Quality), u"good"_s);
        QCOMPARE(studio_word(settings, StudioChoice::Rig), u"white-studio"_s);
        QCOMPARE(studio_word(settings, StudioChoice::Finish), u"satin"_s);
    }

    // A batch ---------------------------------------------------------------

    void a_batch_is_every_metal_of_each_view() {
        const BatchSettings settings{
            .views = {core::StandardView::Top, core::StandardView::Perspective},
            .metals = {std::nullopt, core::Alloy::Gold18kWhite, core::Alloy::Platinum950},
            .folder = {}};
        const auto pictures =
            batch_pictures(BatchKind::Views, settings, core::StandardView::Front, u"my ring"_s);
        QCOMPARE(names_of(pictures),
                 (QStringList{u"my ring-top.png"_s, u"my ring-top-18k-white.png"_s,
                              u"my ring-top-platinum-950.png"_s, u"my ring-perspective.png"_s,
                              u"my ring-perspective-18k-white.png"_s,
                              u"my ring-perspective-platinum-950.png"_s}));
        for (std::size_t index = 0; index < pictures.size(); ++index) {
            const BatchPicture& picture = pictures.at(index);
            QVERIFY(picture.view == settings.views.at(index / 3));
            QVERIFY(picture.metal == settings.metals.at(index % 3));
            QCOMPARE(picture.turn, 0.0F);
        }
        QVERIFY(batch_pictures(BatchKind::Views, {.views = {}, .folder = {}},
                               core::StandardView::Front, u"x"_s)
                    .empty());
    }

    /// The last is a step short of the first, so that they go round and round
    /// with no picture shown twice.
    void a_turntable_goes_round_in_even_steps() {
        const auto pictures = batch_pictures(BatchKind::Turntable, {.frames = 8, .folder = {}},
                                             core::StandardView::Front, u"ring"_s);
        QCOMPARE(pictures.size(), std::size_t{8});
        QCOMPARE(pictures.front().file, u"ring-turntable-001.png"_s);
        QCOMPARE(pictures.back().file, u"ring-turntable-008.png"_s);
        // A name is a name, whatever it holds.
        QCOMPARE(batch_pictures(BatchKind::Turntable, {.frames = 8, .folder = {}},
                                core::StandardView::Front, u"ring%1%2"_s)
                     .front()
                     .file,
                 u"ring%1%2-turntable-001.png"_s);
        QCOMPARE(batch_pictures(BatchKind::Views, {}, core::StandardView::Front, u"ring%1%2"_s)
                     .front()
                     .file,
                 u"ring%1%2-perspective.png"_s);
        for (std::size_t index = 0; index < pictures.size(); ++index) {
            const BatchPicture& picture = pictures.at(index);
            QVERIFY(picture.view == core::StandardView::Front);
            QVERIFY(!picture.metal.has_value());
            QCOMPARE(picture.turn, static_cast<float>(index) * std::numbers::pi_v<float> / 4.0F);
        }
        const auto most = batch_pictures(BatchKind::Turntable, {.frames = 100'000, .folder = {}},
                                         core::StandardView::Front, u"ring"_s);
        QCOMPARE(most.size(), kMaxFrames);
    }

    void the_files_there_are_named() {
        const QTemporaryDir folder;
        const auto pictures = batch_pictures(BatchKind::Turntable, {.frames = 3, .folder = {}},
                                             core::StandardView::Front, u"ring"_s);
        QVERIFY(files_there(pictures, folder.path()).isEmpty());
        QFile file(folder.filePath(pictures.at(1).file));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(files_there(pictures, folder.path()), QStringList{u"ring-turntable-002.png"_s});
    }

    void a_batch_returns() {
        const BatchSettings first = kept_batch_settings();
        QVERIFY(first.views == std::vector{core::StandardView::Perspective});
        QVERIFY(first.metals == std::vector<std::optional<core::Alloy>>{std::nullopt});
        QCOMPARE(first.frames, std::size_t{36});
        QCOMPARE(first.folder, QString());

        const BatchSettings settings{.views = {core::StandardView::Right, core::StandardView::Top},
                                     .metals = {core::Alloy::Gold18kRose, std::nullopt},
                                     .frames = 120,
                                     .folder = u"/tmp/añillo 宝石"_s};
        keep_batch_settings(settings);
        const BatchSettings kept = kept_batch_settings();
        QVERIFY(kept.views == settings.views);
        QVERIFY(kept.metals == settings.metals);
        QCOMPARE(kept.frames, settings.frames);
        QCOMPARE(kept.folder, settings.folder);

        // None chosen is kept too, and what cannot be read is left out.
        keep_batch_settings({.views = {}, .metals = {}, .folder = {}});
        QVERIFY(kept_batch_settings().views.empty());
        QVERIFY(kept_batch_settings().metals.empty());
        QSettings{}.setValue(u"render/batch-views"_s, u"top draft sideways top front"_s);
        QSettings{}.setValue(u"render/batch-frames"_s, 1);
        QVERIFY((kept_batch_settings().views ==
                 std::vector{core::StandardView::Top, core::StandardView::Front}));
        QCOMPARE(kept_batch_settings().frames, std::size_t{36});
    }

    // The order -------------------------------------------------------------

    void an_empty_document_is_refused() {
        const auto order = render_order(geometry::Document{}, default_studio_settings());
        QVERIFY(!order);
        QCOMPARE(order.error(), u"Nothing to render: the document is empty"_s);
    }

    void curves_alone_are_refused() {
        geometry::Document document;
        add_line(document);
        const auto order = render_order(document, default_studio_settings());
        QVERIFY(!order);
        QCOMPARE(order.error(), u"Nothing to render: no object on a visible layer has a surface"_s);
    }

    void each_object_is_shown_as_what_it_is() {
        geometry::Document document;
        add_cube(document, core::Metal{core::Alloy::Platinum950});
        add_gem(document, core::Cut::RoundBrilliant, core::GemMaterial::Ruby);
        add_line(document);
        add_gem(document, core::Cut::RoundCabochon, core::GemMaterial::Emerald);
        const auto order = render_order(document, default_studio_settings());
        QVERIFY(order.has_value());
        QCOMPARE(order->parts.size(), 3U);
        QCOMPARE(order->plain, 0U);
        QCOMPARE(order->without_surface, 1U);
        QVERIFY(metal_at(*order, 0) == core::Alloy::Platinum950);
        QVERIFY(!order->parts.at(0).faceted);
        const auto* ruby = std::get_if<render::GemSurface>(&order->parts.at(1).surface);
        QVERIFY(ruby != nullptr);
        QVERIFY(ruby->material == core::GemMaterial::Ruby);
        QVERIFY(order->parts.at(1).faceted);
        const auto* emerald = std::get_if<render::GemSurface>(&order->parts.at(2).surface);
        QVERIFY(emerald != nullptr);
        QVERIFY(emerald->material == core::GemMaterial::Emerald);
        QVERIFY(!order->parts.at(2).faceted);
        QCOMPARE(render_summary(*order), u"3 objects; 1 curve left out"_s);
    }

    /// A hidden layer is left out whole: it is not rendered, not counted, and
    /// its metal is not the design's.
    void a_hidden_layer_is_left_out() {
        geometry::Document document;
        const core::LayerId hidden = document.layers().next_id();
        push(document, geometry::Edit::add_layer("Sketches", {}));
        add_cube(document);
        push(document, geometry::Edit::set_current_layer(hidden));
        add_cube(document, core::Metal{core::Alloy::Platinum950});
        add_line(document);
        add_cube(document);
        push(document, geometry::Edit::set_current_layer(core::LayerTable::kDefaultLayer));
        QCOMPARE(render_order(document, default_studio_settings()).value().parts.size(), 3U);

        push(document, geometry::Edit::set_layer_visible(hidden, false));
        const auto order = render_order(document, default_studio_settings());
        QVERIFY(order.has_value());
        QCOMPARE(order->parts.size(), 1U);
        QVERIFY(order->parts.front().id == document.model().objects().front().id);
        QCOMPARE(order->plain, 1U);
        QCOMPARE(order->without_surface, 0U);
        QVERIFY(order->plain_metal == kFirstMetal);
    }

    void plain_solids_are_counted_and_shown_in_the_designs_metal() {
        geometry::Document document;
        add_cube(document);
        const auto none = render_order(document, default_studio_settings());
        QVERIFY(none.has_value());
        QVERIFY(metal_at(*none, 0) == kFirstMetal);
        QCOMPARE(render_summary(*none),
                 u"1 object; 1 with no metal of its own, shown in 18k yellow gold"_s);

        // Of two as many, the one met first.
        add_cube(document, core::Metal{core::Alloy::Platinum950});
        add_cube(document, core::Metal{core::Alloy::Gold18kWhite});
        const auto tie = render_order(document, default_studio_settings());
        QVERIFY(tie.has_value());
        QVERIFY(metal_at(*tie, 0) == core::Alloy::Platinum950);

        add_cube(document, core::Metal{core::Alloy::Gold18kWhite});
        add_cube(document);
        const auto most = render_order(document, default_studio_settings());
        QVERIFY(most.has_value());
        QCOMPARE(most->plain, 2U);
        QVERIFY(metal_at(*most, 0) == core::Alloy::Gold18kWhite);
        QVERIFY(metal_at(*most, 1) == core::Alloy::Platinum950);
        QVERIFY(metal_at(*most, 4) == core::Alloy::Gold18kWhite);

        // The metal the studio is set to wins, for the plain ones alone.
        StudioSettings settings = default_studio_settings();
        settings.metal = core::Alloy::Gold18kRose;
        const auto chosen = render_order(document, settings);
        QVERIFY(chosen.has_value());
        QVERIFY(metal_at(*chosen, 0) == core::Alloy::Gold18kRose);
        QVERIFY(metal_at(*chosen, 1) == core::Alloy::Platinum950);
    }

private:
    /// What a picture's size refuses `width` by `height` with.
    static std::string size_refusal(unsigned width, unsigned height) {
        const auto size = render::ImageSize::make(width, height);
        if (size) {
            qFatal("A picture of %u by %u is not refused", width, height);
        }
        return size.error().message;
    }
};

}  // namespace

int run_render_order_tests(int argc, char** argv) {
    RenderOrderTest test;
    return QTest::qExec(&test, argc, argv);
}

}  // namespace lilivy::ui::test

#include "render_order_test.moc"
