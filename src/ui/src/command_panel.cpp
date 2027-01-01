// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/command_panel.hpp"

#include <QEvent>
#include <QFont>
#include <QFontDatabase>
#include <QKeyCombination>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QLocale>
#include <QObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QVBoxLayout>
#include <QWidget>
#include <QtLogging>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "command_panel_internal.hpp"
#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/command_line.hpp"
#include "lilivy/core/cutter.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/spacing.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/cutter.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/fillet.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/setting.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/surface.hpp"
#include "lilivy/geometry/sweep.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "lilivy/ui/alloy_title.hpp"
#include "lilivy/ui/command_catalogue.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/gem_titles.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/language.hpp"
#include "lilivy/ui/layer_colours.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/osnap.hpp"
#include "lilivy/ui/placement.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/standard_layers.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "lilivy/ui/viewport_grid.hpp"

namespace lilivy::ui {
namespace {

using core::ArgumentKind;
using core::ArgumentSpec;
using core::Millimetres;
using core::ParsedCommand;
using detail::argument_at;
using detail::command_placeholder;
using detail::kGapDecimals;
using detail::kGapSlack;
using detail::kPrompt;
using detail::kSpacingTries;
using detail::length_at;
using detail::Made;
using geometry::Edit;
using namespace Qt::StringLiterals;

ArgumentSpec length(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Length};
}

ArgumentSpec text(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Text};
}

ArgumentSpec point(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Point};
}

ArgumentSpec count(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Count};
}

ArgumentSpec angle(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Angle};
}

ArgumentSpec number(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Number};
}

/// A point a command may go without, taking its own default.
ArgumentSpec optional_point(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Point, .optional = true};
}

/// A word, a length or an angle a command may go without, taking its own
/// default.
ArgumentSpec optional_text(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Text, .optional = true};
}

ArgumentSpec optional_length(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Length, .optional = true};
}

ArgumentSpec optional_count(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Count, .optional = true};
}

ArgumentSpec optional_angle(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Angle, .optional = true};
}

/// Two points or more, as a line through them takes: the last argument of a
/// command.
ArgumentSpec points(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Point, .repeats = true, .least = 2};
}

std::string text_at(const ParsedCommand& command, std::size_t index) {
    return argument_at<std::string>(command, index);
}

core::Point3 point_at(const ParsedCommand& command, std::size_t index) {
    return argument_at<core::Point3>(command, index);
}

std::uint32_t count_at(const ParsedCommand& command, std::size_t index) {
    return argument_at<std::uint32_t>(command, index);
}

/// A point argument read as a direction: an axis or a normal.
core::Vector3 vector_at(const ParsedCommand& command, std::size_t index) {
    const core::Point3 tip = point_at(command, index);
    return core::Vector3{.x = tip.x, .y = tip.y, .z = tip.z};
}

/// The points of a polyline or a curve, typed as a run, and whether they
/// close: a run of four or more points whose last is its first again is
/// closed, and the repeated point dropped. (Three, the first again last,
/// go out and back.)
struct Run {
    std::vector<core::Point3> points;
    bool closed;
};

Run run_from(const ParsedCommand& command) {
    Run run{.points = {}, .closed = false};
    run.points.reserve(command.arguments.size());
    for (std::size_t index = 0; index < command.arguments.size(); ++index) {
        run.points.push_back(point_at(command, index));
    }
    constexpr std::size_t kLeastToClose = 4;
    if (run.points.size() >= kLeastToClose) {
        const core::Point3& first = run.points.front();
        const core::Point3& last = run.points.back();
        if (std::hypot(last.x - first.x, last.y - first.y, last.z - first.z) <
            geometry::kModelingTolerance.value()) {
            run.points.pop_back();
            run.closed = true;
        }
    }
    return run;
}

/// The normal of the plane a circle or a rectangle is drawn in: the Top
/// view's, until construction planes come.
constexpr core::Vector3 kUp{.x = 0.0, .y = 0.0, .z = 1.0};

/// No upper bound on how many objects a command takes.
constexpr std::size_t kAny = std::numeric_limits<std::size_t>::max();

/// The significant digits a cut's ratio is told in: 1.33 for an oval
/// cabochon's 4/3, 1.05 for an asscher's.
constexpr int kRatioDigits = 3;

/// How far apart, at most, `gems along` samples its curve: a stone's
/// centre lies on the chords between the samples, which stand off a 5 mm
/// radius by 0.06 µm.
constexpr Millimetres kAlongStep{0.05};

/// Points in the round brilliant `gem`, near enough to each other that a prong
/// or a rail which runs about a tenth of a millimetre into it holds one: its
/// girdle's outline, the same drawn in to the middle, and the same again up the
/// crown to the table and down the pavilion to the culet, just inside them.
std::vector<core::Point3> points_in(const core::Gem& gem) {
    /// The outline drawn in to `share` of itself, `z` above the girdle.
    struct Level {
        double share;
        double z;
    };
    const core::ProportionValues& cut = gem.proportions().values();
    const double radius = gem.size().width().value() / 2.0;
    const auto slope = [](core::Degrees angle) {
        constexpr double kHalfTurn = 180.0;
        return std::tan(angle.value() * std::numbers::pi / kHalfTurn);
    };
    const double table = radius * (1.0 - cut.table) * slope(cut.crown_angle);
    const double culet = -radius * slope(cut.pavilion_angle);
    // The circle in the table, which is as wide as it says across its eight
    // corners.
    const double flat = cut.table * std::cos(std::numbers::pi / 8.0);
    std::vector<Level> levels{{.share = 1.0, .z = 0.0}};
    constexpr double kApart = 0.25;
    constexpr int kFewest = 4;
    constexpr double kShortOfTheMiddle = 0.95;
    const int steps = std::max(kFewest, static_cast<int>(std::ceil(radius / kApart)));
    for (int step = 1; step <= steps; ++step) {
        const double in = std::min(static_cast<double>(step) / steps, kShortOfTheMiddle);
        levels.push_back({.share = 1.0 - in, .z = 0.0});
        levels.push_back({.share = 1.0 - in, .z = in * culet});
        levels.push_back({.share = std::lerp(1.0, flat, in), .z = in * table});
    }
    const core::Outline outline = core::girdle_outline(gem);
    std::vector<core::Point3> inside;
    inside.reserve(levels.size() * outline.points.size());
    for (const Level& level : levels) {
        std::ranges::transform(
            outline.points, std::back_inserter(inside), [&gem, &level](const core::Point2& point) {
                return gem.frame().place(
                    {.x = level.share * point.x, .y = level.share * point.y, .z = level.z});
            });
    }
    return inside;
}

/// Whether `point` is in `box`, or on it.
bool in_box(const core::Aabb& box, const core::Point3& point) {
    return box.min.x <= point.x && point.x <= box.max.x && box.min.y <= point.y &&
           point.y <= box.max.y && box.min.z <= point.z && point.z <= box.max.z;
}

/// The line the log gives for `count` seats cut in `metal`, and the gems
/// named `missing`, which do not touch it and have none: the first few by
/// name.
QString seats_line(std::size_t count, const QStringList& missing, const QString& metal) {
    QString cut =
        count == 1 ? CommandPanel::tr("Cut 1 seat") : CommandPanel::tr("Cut %1 seats").arg(count);
    if (missing.isEmpty()) {
        return cut;
    }
    if (missing.size() == 1) {
        return CommandPanel::tr("%1. %2").arg(
            cut, CommandPanel::tr("'%1' does not touch '%2' and has no seat")
                     .arg(missing.front(), metal));
    }
    constexpr qsizetype kNamed = 3;
    QString names = missing.first(std::min(missing.size(), kNamed)).join(u", "_s);
    if (missing.size() > kNamed) {
        names = CommandPanel::tr("%1 and %2 more").arg(names).arg(missing.size() - kNamed);
    }
    return CommandPanel::tr("%1. %2").arg(
        cut, CommandPanel::tr("%1 gems do not touch '%2' and have no seat: %3")
                 .arg(QString::number(missing.size()), metal, names));
}

/// A gem to be seated, and its name.
struct Stone {
    core::Gem gem;
    std::string name;
};

/// The seats to cut for some stones, and the names of those that have none.
struct Seating {
    std::vector<geometry::Seat> cutting;
    QStringList missing;
};

/// The seats of `stones` in `metal`, named `name`. A gem whose cutter misses
/// the metal has none, and the log's line says so; refused if none has one:
/// there is then no step to undo. A stage of `interrupt` per cutter, and the
/// last left for the difference.
std::expected<Seating, geometry::GeometryError> seats_in(const geometry::Shape& metal,
                                                         const std::string& name,
                                                         std::span<const Stone> stones,
                                                         const geometry::Interrupt& interrupt) {
    const std::size_t stages = stones.size() + 1;
    std::vector<geometry::Seat> seats;
    std::vector<geometry::Shape> cutters;
    std::vector<std::vector<core::Point3>> hollows;
    seats.reserve(stones.size());
    for (std::size_t index = 0; index < stones.size(); ++index) {
        if (interrupt.stopped()) {
            return std::unexpected(geometry::GeometryError{
                .kind = geometry::GeometryErrorKind::Cancelled,
                .message = core::phrase("Message", "cutting the seats was cancelled")});
        }
        interrupt.stage(index, stages);
        auto seat = geometry::make_seat(stones[index].gem, core::CutterSpec::standard());
        if (!seat) {
            return std::unexpected(geometry::GeometryError{
                .kind = seat.error().kind,
                .message = core::Message{core::marked("Message", "No cutter for '%1': %2"),
                                         stones[index].name, seat.error().message}});
        }
        cutters.push_back(seat->cutter);
        hollows.push_back(seat->hollow);
        seats.push_back(*std::move(seat));
    }
    interrupt.stage(stones.size(), stages);
    const auto touching = geometry::which_overlap(metal, cutters, hollows, interrupt);
    if (!touching) {
        return std::unexpected(touching.error());
    }
    Seating found;
    for (std::size_t index = 0; index < seats.size(); ++index) {
        if ((*touching)[index]) {
            found.cutting.push_back(std::move(seats[index]));
        } else {
            found.missing.append(QString::fromStdString(stones[index].name));
        }
    }
    if (found.cutting.empty()) {
        return std::unexpected(geometry::GeometryError{
            .kind = geometry::GeometryErrorKind::InvalidArgument,
            .message = core::Message{
                core::marked("Message", "No gem touches '%1': no seat was cut"), name}});
    }
    return found;
}

/// How far past a loop's even chord, as a share of it, a retry spaces its
/// row: beyond the share `core::space_along` lets a chord fall short of
/// the spacing and still take it, so the loop takes one stone fewer.
constexpr double kPastTheChord = 1e-9;

/// The middle of `points`: their mean.
core::Point3 middle_of(std::span<const core::Point3> points) {
    core::Point3 sum{.x = 0.0, .y = 0.0, .z = 0.0};
    for (const core::Point3& each : points) {
        sum.x += each.x;
        sum.y += each.y;
        sum.z += each.z;
    }
    const auto many = static_cast<double>(std::max<std::size_t>(points.size(), 1));
    return {.x = sum.x / many, .y = sum.y / many, .z = sum.z / many};
}

/// How near the girdles of the nearest two neighbours in the row `gems`
/// come: each stone and the next, and round a loop (`closed`) the last and
/// the first too, unless there are only two. Stones that are no
/// neighbours, on a curve that doubles back, are not measured. Infinite
/// for fewer than two.
double nearest_gap(std::span<const core::Gem> gems, bool closed) {
    const std::size_t pairs = closed && gems.size() > 2 ? gems.size() : gems.size() - 1;
    double nearest = std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; gems.size() > 1 && index < pairs; ++index) {
        nearest = std::min(nearest,
                           core::girdle_gap(gems[index], gems[(index + 1) % gems.size()]).value());
    }
    return nearest;
}

/// Whether every one of `shapes` is a flat closed curve: what capping
/// them into a solid needs.
bool all_flat_closed(std::span<const geometry::Shape> shapes) {
    return std::ranges::all_of(shapes, &geometry::is_flat_closed_curve);
}

/// Whether `key` is one of the Edit menu's undo or redo keys
/// (MainWindow: the platform's, plus Ctrl+Y and Ctrl+Shift+Z).
bool is_undo_key(const QKeyEvent& key) {
    const QKeyCombination combination = key.keyCombination();
    return key.matches(QKeySequence::Undo) || key.matches(QKeySequence::Redo) ||
           combination == (Qt::CTRL | Qt::Key_Y) ||
           combination == (Qt::CTRL | Qt::SHIFT | Qt::Key_Z);
}

/// Why a command that changes a shape or a role leaves `gem` out: a gem
/// keeps its cut's shape and stays a gem (ADR022).
QString gem_refusal(const geometry::Object& gem) {
    return CommandPanel::tr(
               "'%1' is a gem, which keeps the shape of its cut and is never metal: "
               "deselect it first")
        .arg(QString::fromStdString(gem.name));
}

/// The prongs of a head for `gem`, named `name`: its standard spec with
/// `prongs` and `wire` in place of its count and wire where given, the tip
/// and the feet following the wire (`core::ProngSpec::standard`); or why
/// not, a count or a wire out of range, or fewer prongs than its cut's
/// corners.
std::expected<core::ProngSpec, QString> head_spec(const std::string& name, const core::Gem& gem,
                                                  std::optional<std::uint32_t> prongs,
                                                  std::optional<Millimetres> wire) {
    // A typed wire carries the tip and the feet with it, as the standard's.
    auto spec =
        wire ? core::ProngSpec::standard(gem, *wire)
             : std::expected<core::ProngSpec, core::SettingError>{core::ProngSpec::standard(gem)};
    if (spec && prongs) {
        core::ProngValues values = spec->values();
        values.count = *prongs;
        spec = core::ProngSpec::make(values);
    }
    if (!spec) {
        return std::unexpected(CommandPanel::tr("A head takes %1 to %2 prongs of %3 to %4 mm wire")
                                   .arg(core::ProngSpec::kCountMinimum)
                                   .arg(core::ProngSpec::kCountMaximum)
                                   .arg(core::ProngSpec::kWireMinimum)
                                   .arg(core::ProngSpec::kWireMaximum));
    }
    if (const std::uint32_t least = core::least_prongs(gem.cut()); spec->values().count < least) {
        return std::unexpected(CommandPanel::tr("'%1' takes %2 prongs at least, one on each corner")
                                   .arg(QString::fromStdString(name))
                                   .arg(least));
    }
    return *spec;
}

/// Why the halo `layout` of `stone` mm stones on `prongs` about `centre`
/// cannot be made, or nothing if it can.
std::optional<QString> halo_refusal(
    const std::expected<core::HaloLayout, core::SettingError>& layout, Millimetres stone,
    const core::ProngSpec& prongs, const std::string& centre) {
    const QString name = QString::fromStdString(centre);
    const QString size = QLocale().toString(stone.value());
    if (!layout && layout.error() == core::SettingError::GapTooWide) {
        return CommandPanel::tr(
                   "Stones of %1 mm about '%2' come further apart than their %3 mm prongs can "
                   "hold: type a gap under %3 mm, or another stone size")
            .arg(size, name, QLocale().toString(prongs.values().wire.value()));
    }
    if (!layout) {
        return CommandPanel::tr("The halo about '%1' has a place that is not finite").arg(name);
    }
    if (layout->stones.empty()) {
        return CommandPanel::tr("No ring of 3 stones of %1 mm fits about '%2'").arg(size, name);
    }
    return std::nullopt;
}

/// That `count` objects are in `alloy` already, or in none.
QString already_cast(std::size_t count, const std::optional<core::Alloy>& alloy) {
    if (!alloy) {
        return count == 1 ? CommandPanel::tr("The object is already plain")
                          : CommandPanel::tr("The %1 objects are already plain").arg(count);
    }
    const QString title = alloy_title(*alloy);
    return count == 1 ? CommandPanel::tr("The object is already %1").arg(title)
                      : CommandPanel::tr("The %1 objects are already %2").arg(count).arg(title);
}

/// That `count` objects have been put in `alloy`, or in none.
QString now_cast(std::size_t count, const std::optional<core::Alloy>& alloy) {
    if (!alloy) {
        return count == 1 ? CommandPanel::tr("1 object is now plain")
                          : CommandPanel::tr("%1 objects are now plain").arg(count);
    }
    const QString title = alloy_title(*alloy);
    return count == 1 ? CommandPanel::tr("1 object is now %1").arg(title)
                      : CommandPanel::tr("%1 objects are now %2").arg(count).arg(title);
}

/// The shapes of a job's inputs, in their order: owned by the job.
std::vector<geometry::Shape> shapes_of(std::span<const JobInput> inputs) {
    std::vector<geometry::Shape> shapes;
    shapes.reserve(inputs.size());
    std::ranges::transform(inputs, std::back_inserter(shapes), &JobInput::shape);
    return shapes;
}

/// The longest start that every one of `names` shares.
std::string common_start(const std::vector<std::string>& names) {
    std::string start = names.front();
    for (const std::string& name : names) {
        const auto [ends, unused] = std::ranges::mismatch(start, name);
        start.erase(ends, start.end());
    }
    return start;
}

}  // namespace

CommandPanel::CommandPanel(DocumentController& document, ViewportGrid& viewports)
    : document_{&document},
      viewports_{&viewports},
      input_{&make_child<QLineEdit>(*this)},
      log_{&make_child<QPlainTextEdit>(*this)} {
    add_command("box", {length("x"), length("y"), length("z")}, &CommandPanel::run_box);
    add_command("undo", {}, &CommandPanel::run_undo);
    add_command("redo", {}, &CommandPanel::run_redo);
    add_command("layer new", {text("name")}, &CommandPanel::run_layer_new);
    add_command("layer current", {text("name")}, &CommandPanel::run_layer_current);
    add_command("zoom extents", {}, &CommandPanel::run_zoom_extents);
    for (const char* name :
         {"view four", "view perspective", "view top", "view front", "view right"}) {
        add_command(name, {}, &CommandPanel::run_view);
    }
    add_command("delete", {}, &CommandPanel::run_delete);
    add_command("select all", {}, &CommandPanel::run_select_all);
    add_command("select none", {}, &CommandPanel::run_select_none);
    add_command("line", {point("from"), point("to")}, &CommandPanel::run_line);
    add_command("polyline", {points("point")}, &CommandPanel::run_polyline);
    add_command("circle", {point("centre"), length("radius")}, &CommandPanel::run_circle);
    add_command("arc", {point("start"), point("through"), point("end")}, &CommandPanel::run_arc);
    add_command("curve", {points("point")}, &CommandPanel::run_curve);
    add_command("rectangle", {point("corner"), point("opposite")}, &CommandPanel::run_rectangle);
    add_command("sphere", {point("centre"), length("radius")}, &CommandPanel::run_sphere);
    add_command("cylinder",
                {point("base"), point("axis direction"), length("radius"), length("height")},
                &CommandPanel::run_cylinder);
    add_command("cone",
                {point("base"), point("axis direction"), length("base radius"),
                 length("top radius"), length("height")},
                &CommandPanel::run_cone);
    add_command("torus",
                {point("centre"), point("axis direction"), length("major"), length("minor")},
                &CommandPanel::run_torus);
    add_command("extrude", {point("vector")}, &CommandPanel::run_extrude);
    add_command("revolve", {point("axis point"), point("axis direction"), count("degrees")},
                &CommandPanel::run_revolve);
    add_command("sweep one", {}, &CommandPanel::run_sweep_one);
    add_command("sweep two", {}, &CommandPanel::run_sweep_two);
    add_command("loft", {}, &CommandPanel::run_loft);
    add_command("union", {}, &CommandPanel::run_union);
    add_command("difference", {}, &CommandPanel::run_difference);
    add_command("intersection", {}, &CommandPanel::run_intersection);
    add_command("fillet", {length("radius")}, &CommandPanel::run_fillet);
    add_command("chamfer", {length("distance")}, &CommandPanel::run_chamfer);
    add_command("metal", {text("alloy")}, &CommandPanel::run_metal);
    add_command("gem",
                {text("cut"), text("size"), optional_text("material"), optional_length("depth"),
                 optional_angle("angle")},
                &CommandPanel::run_gem);
    add_command("cutter", {}, &CommandPanel::run_cutter);
    add_command("cut gems", {}, &CommandPanel::run_cut_gems);
    add_command("head", {optional_count("prongs"), optional_length("wire")},
                &CommandPanel::run_head);
    add_command("gems along",
                {text("cut"), text("size"), length("gap"), optional_text("material"),
                 optional_length("depth")},
                &CommandPanel::run_gems_along);
    add_command("halo", {length("size"), optional_length("gap")}, &CommandPanel::run_halo);
    add_command("pave", {text("cut"), text("size"), length("gap"), optional_text("material")},
                &CommandPanel::run_pave);
    add_command("ring rail", {text("scale"), text("size")}, &CommandPanel::run_ring_rail);
    add_command("ring profile", {text("kind"), length("width"), length("thickness")},
                &CommandPanel::run_ring_profile);
    add_command("ring shank",
                {text("scale"), text("size"), text("kind"), length("width"), length("thickness"),
                 optional_length("top width"), optional_length("top thickness")},
                &CommandPanel::run_ring_shank);
    add_command("move", {point("vector")}, &CommandPanel::run_move);
    add_command("rotate",
                {angle("angle"), optional_point("axis point"), optional_point("axis direction")},
                &CommandPanel::run_rotate);
    add_command("scale", {number("factor")}, &CommandPanel::run_scale);
    // A word for each thing the studio can be set to, and a file, in any
    // order.
    add_command("render",
                std::vector<ArgumentSpec>(kStudioChoices.size() + 1, optional_text("setting")),
                &CommandPanel::run_render);
    // As many words as say something new: every view and metal, the other
    // things the studio can be set to, a folder and `replace`.
    add_command("batch",
                std::vector<ArgumentSpec>(studio_options(StudioChoice::View).size() +
                                              studio_options(StudioChoice::Metal).size() +
                                              kStudioChoices.size(),
                                          optional_text("setting")),
                &CommandPanel::run_batch);
    add_command("turntable",
                std::vector<ArgumentSpec>(kStudioChoices.size() + 3, optional_text("setting")),
                &CommandPanel::run_turntable);

    const QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    log_->setObjectName(u"command_log"_s);
    log_->setReadOnly(true);
    log_->setFont(fixed);
    log_->setFocusPolicy(Qt::NoFocus);
    input_->setObjectName(u"command_input"_s);
    input_->setFont(fixed);
    input_->setPlaceholderText(command_placeholder());
    input_->installEventFilter(this);

    auto& column = make_child<QVBoxLayout>(*this);
    setLayout(&column);
    column.addWidget(log_);
    column.addWidget(input_);
    setFocusProxy(input_);

    connect(input_, &QLineEdit::returnPressed, this, &CommandPanel::entered);
    connect(document_, &DocumentController::rejected, this,
            [this](const QString& reason) { rejection_ = reason; });
    // A command that waits for edges picks them on the shape it began
    // with, and one that waits for its arguments may take the selection:
    // any change under either cancels it.
    connect(document_, &DocumentController::changed, this, [this] {
        // A double-click takes back only what the last click ran, while
        // that is still the document's last change.
        ran_by_click_.reset();
        changed_ = true;
        // A wait for points on surfaces changes the document itself.
        if (prompt_ && !answering_) {
            cancel_prompt(tr("Cancelled: the document changed"));
        }
    });
    // Another document has none of the objects the command works on.
    connect(document_, &DocumentController::document_replaced, this, [this] {
        if (prompt_) {
            cancel_prompt(tr("Cancelled: another document was opened"));
        }
    });
    connect(document_, &DocumentController::selection_changed, this, [this] {
        if (prompt_ && !answering_) {
            cancel_prompt(tr("Cancelled: the selection changed"));
        }
    });
    // A job that ends without landing says why: cancelled, or refused.
    connect(&document_->jobs(), &GeometryJobs::failed, this, [this](const QString& reason) {
        report(reason);
        if (std::exchange(own_job_, false)) {
            settle(false);
        }
    });
    connect(viewports_, &ViewportGrid::hovered, this, &CommandPanel::hover);
    connect(viewports_, &ViewportGrid::hover_left, viewports_, &ViewportGrid::clear_marker);
    connect(viewports_, &ViewportGrid::hover_left, this, [this] {
        last_hover_.reset();
        if (SurfacePrompt* placing = surface_prompt()) {
            placing->normal_line.reset();  // No face is under the cursor.
            show_overlay();
        }
        Q_EMIT this->pointed(std::nullopt);
    });
}

bool CommandPanel::eventFilter(QObject* watched, QEvent* event) {
    const auto* key = dynamic_cast<const QKeyEvent*>(event);
    if (watched != input_ || key == nullptr) {
        return QWidget::eventFilter(watched, event);
    }
    // The line edit claims the undo keys for its own text; left unclaimed,
    // they reach the Edit menu and undo the document, which is what a user
    // who has just entered a command means.
    if (event->type() == QEvent::ShortcutOverride) {
        if (is_undo_key(*key)) {
            event->ignore();
            return true;
        }
        // Esc cancels a command that waits; else, with something typed, it
        // clears the line, and with nothing typed it cancels a job that
        // runs; else it goes on to the window's Esc, Select None.
        if (key->keyCombination() == QKeyCombination(Qt::Key_Escape) &&
            (prompt_ || !input_->text().isEmpty() || document_->busy())) {
            event->accept();
            return true;
        }
        // Del with nothing typed, and nothing waiting, has no text to
        // delete: it goes on to Edit > Delete, as Esc goes to Select None.
        // The keypad modifier is how the keypad's Del arrives.
        if (key->key() == Qt::Key_Delete &&
            (key->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier && !prompt_ &&
            input_->text().isEmpty()) {
            event->ignore();
            return true;
        }
        return false;
    }
    // The keypad modifier is how an arrow arrives on macOS, and from the
    // keypad elsewhere.
    if (event->type() != QEvent::KeyPress ||
        (key->modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier) {
        return false;
    }
    switch (key->key()) {
        case Qt::Key_Up:
            recall(true);
            return true;
        case Qt::Key_Down:
            recall(false);
            return true;
        case Qt::Key_Tab:
            return complete();
        case Qt::Key_Escape:
            if (!prompt_ && !input_->text().isEmpty()) {
                input_->clear();
                draft_.clear();
                recalled_ = history_.size();
                return true;
            }
            return escape();
        default:
            return false;
    }
}

void CommandPanel::add_command(const std::string& name, std::vector<ArgumentSpec> arguments,
                               Handler handler) {
    // One without a title could not be asked for in any other language.
    for (const ArgumentSpec& argument : arguments) {
        if (!argument.optional && detail::argument_title(argument).isEmpty()) {
            qFatal("The argument '%s' of '%s' has no title", argument.name.c_str(), name.c_str());
        }
    }
    const core::HandlerId id{static_cast<std::uint32_t>(handlers_.size())};
    if (!registry_.add({.name = name, .arguments = std::move(arguments), .handler = id})) {
        qFatal("Cannot register the command '%s'", name.c_str());
    }
    handlers_.push_back(handler);
}

void CommandPanel::entered() {
    ran_by_click_.reset();
    if (argument_prompt() != nullptr) {
        // The line is the answer to what the command asks for.
        const QString line = input_->text().replace(u'\t', u' ');
        input_->clear();
        draft_.clear();
        recalled_ = history_.size();
        answer(line);
        return;
    }
    if (surface_prompt() != nullptr) {
        // A point typed, with world +Z as its normal; Enter on an empty
        // line ends the wait.
        const QString line = input_->text().replace(u'\t', u' ');
        input_->clear();
        draft_.clear();
        recalled_ = history_.size();
        if (line.trimmed().isEmpty()) {
            finish_surface_prompt();
            return;
        }
        report(kPrompt.toString() + line);
        const auto given = core::parse_argument(
            line.toStdString(), ArgumentSpec{.name = "point", .kind = ArgumentKind::Point});
        if (!given) {
            report_error(given.error().column, translated(given.error().message));
        } else if (const auto* typed = std::get_if<core::Point3>(&given->value)) {
            // A point argument parses to a point.
            answer_surface(geometry::SurfacePoint{
                .point = *typed, .normal = kUp, .face_normal = kUp, .sheet = std::nullopt});
        }
        say_surface_answer();
        return;
    }
    if (prompt_) {
        // A command waits for edges: Enter on an empty line ends it, and
        // nothing typed runs until it has.
        const bool typed = !input_->text().trimmed().isEmpty();
        input_->clear();
        draft_.clear();
        recalled_ = history_.size();
        if (typed) {
            report(tr("Enter on an empty line finishes picking edges; Esc cancels"));
        } else {
            finish_edge_prompt();
        }
        return;
    }
    // A tab (pasted in) is a space: one column wide, as the caret counts it.
    const QString line = input_->text().replace(u'\t', u' ');
    input_->clear();
    draft_.clear();
    submit(line, true);
    recalled_ = history_.size();
}

void CommandPanel::run(const QString& line) {
    ran_by_click_.reset();
    end_wait();
    submit(QString(line).replace(u'\t', u' '), false);
}

bool CommandPanel::escape() {
    if (prompt_) {
        input_->clear();
        draft_.clear();
        recalled_ = history_.size();
        return end_wait();
    }
    if (document_->busy()) {
        // The job says so when it ends (`GeometryJobs::failed`).
        document_->jobs().cancel();
        return true;
    }
    return false;
}

std::vector<QString> CommandPanel::command_names() const {
    std::vector<QString> names;
    names.reserve(registry_.commands().size());
    std::ranges::transform(
        registry_.commands(), std::back_inserter(names),
        [](const core::CommandSpec& spec) { return QString::fromStdString(spec.name); });
    return names;
}

std::span<const ArgumentSpec> CommandPanel::arguments_of(std::string_view name) const {
    const auto& commands = registry_.commands();
    const auto found = std::ranges::find(commands, name, &core::CommandSpec::name);
    return found == commands.end() ? std::span<const ArgumentSpec>{} : found->arguments;
}

void CommandPanel::submit(const QString& line, bool remember) {
    if (line.trimmed().isEmpty()) {
        return;
    }
    if (remember && (history_.empty() || history_.back() != line)) {
        history_.push_back(line);
    }
    report(kPrompt.toString() + line);
    auto parsed = registry_.parse_leading(line.toStdString());
    if (!parsed) {
        report_error(parsed.error().column, translated(parsed.error().message));
        settle(false);
        return;
    }
    run_or_ask(*std::move(parsed));
}

void CommandPanel::recall(bool older) {
    if (older) {
        if (recalled_ == 0) {
            return;
        }
        if (recalled_ == history_.size()) {
            draft_ = input_->text();
        }
        --recalled_;
        input_->setText(history_.at(recalled_));
    } else {
        if (recalled_ >= history_.size()) {
            return;
        }
        ++recalled_;
        input_->setText(recalled_ == history_.size() ? draft_ : history_.at(recalled_));
    }
}

bool CommandPanel::complete() {
    const std::string typed = input_->text().toStdString();
    const std::vector<std::string> names = registry_.completions(typed);
    if (names.empty()) {
        return false;
    }
    if (names.size() == 1) {
        input_->setText(QString::fromStdString(names.front()) + u' ');
        return true;
    }
    const std::string start = common_start(names);
    if (start.size() > typed.size()) {
        input_->setText(QString::fromStdString(start));
        return true;
    }
    QStringList listed;
    for (const std::string& name : names) {
        listed.append(QString::fromStdString(name));
    }
    report(listed.join(u", "_s));
    return true;
}

void CommandPanel::run_box(const ParsedCommand& command) {
    const Millimetres size_x = length_at(command, 0);
    const Millimetres size_y = length_at(command, 1);
    const Millimetres size_z = length_at(command, 2);
    add_shape(tr("Box"), geometry::make_box(size_x, size_y, size_z),
              tr("Added a %1 × %2 × %3 mm box")
                  .arg(size_x.value())
                  .arg(size_y.value())
                  .arg(size_z.value()));
}

void CommandPanel::run_undo(const ParsedCommand& /*command*/) {
    if (!document_->document().can_undo()) {
        report(tr("Nothing to undo"));
        return;
    }
    document_->undo();
    report(tr("Undone"));
}

void CommandPanel::run_redo(const ParsedCommand& /*command*/) {
    if (!document_->document().can_redo()) {
        report(tr("Nothing to redo"));
        return;
    }
    rejection_.clear();
    document_->redo();
    report(rejection_.isEmpty() ? tr("Redone") : rejection_);
}

void CommandPanel::run_layer_new(const ParsedCommand& command) {
    std::string name = text_at(command, 0);
    const QString done = tr("Added the layer %1").arg(QString::fromStdString(name));
    push(Edit::add_layer(std::move(name), new_layer_colour(document_->document().layers())), done);
}

void CommandPanel::run_layer_current(const ParsedCommand& command) {
    const std::string name = text_at(command, 0);
    const auto& layers = document_->document().layers();
    const auto id = layers.id_of(name);
    if (!id) {
        report_error(command.arguments.at(0).column,
                     tr("No layer is named '%1'").arg(QString::fromStdString(name)));
        return;
    }
    if (*id == layers.current()) {
        report(tr("%1 is already the current layer").arg(QString::fromStdString(name)));
        return;
    }
    push(Edit::set_current_layer(*id),
         tr("%1 is now the current layer").arg(QString::fromStdString(name)));
}

void CommandPanel::run_zoom_extents(const ParsedCommand& /*command*/) {
    viewports_->zoom_extents();
    report(tr("Zoomed to the extents"));
}

void CommandPanel::run_view(const ParsedCommand& command) {
    std::optional<core::StandardView> layout;
    if (command.name == "view perspective") {
        layout = core::StandardView::Perspective;
    } else if (command.name == "view top") {
        layout = core::StandardView::Top;
    } else if (command.name == "view front") {
        layout = core::StandardView::Front;
    } else if (command.name == "view right") {
        layout = core::StandardView::Right;
    }
    viewports_->set_maximised(layout);
    report(layout ? tr("%1 fills the view area").arg(view_title(*layout))
                  : tr("Showing the four views"));
}

void CommandPanel::run_delete(const ParsedCommand& /*command*/) {
    const auto ids = document_->selection().ids();
    if (ids.empty()) {
        report(tr("Nothing is selected"));
        return;
    }
    // Counted now: the push lets go of the deleted objects' ids.
    const QString done =
        ids.size() == 1 ? tr("Deleted 1 object") : tr("Deleted %1 objects").arg(ids.size());
    std::vector<Edit> removals;
    removals.reserve(ids.size());
    for (const geometry::ObjectId id : ids) {
        removals.push_back(Edit::remove_object(id));
    }
    // One edit, one undo step; an object on a locked layer refuses all of it.
    push(Edit::group(std::move(removals)), done);
}

void CommandPanel::run_select_all(const ParsedCommand& /*command*/) {
    document_->select_all();
    const std::size_t count = document_->selection().ids().size();
    report(count == 1 ? tr("1 object selected") : tr("%1 objects selected").arg(count));
}

void CommandPanel::run_select_none(const ParsedCommand& /*command*/) {
    document_->select_none();
    report(tr("Nothing is selected"));
}

void CommandPanel::run_line(const ParsedCommand& command) {
    add_shape(tr("Line"), geometry::make_line(point_at(command, 0), point_at(command, 1)),
              tr("Added a line"));
}

void CommandPanel::run_polyline(const ParsedCommand& command) {
    const Run run = run_from(command);
    add_shape(tr("Polyline"), geometry::make_polyline(run.points, run.closed),
              run.closed ? tr("Added a closed polyline of %1 points").arg(run.points.size())
                         : tr("Added a polyline of %1 points").arg(run.points.size()));
}

void CommandPanel::run_circle(const ParsedCommand& command) {
    const Millimetres radius = length_at(command, 1);
    add_shape(tr("Circle"), geometry::make_circle(point_at(command, 0), kUp, radius),
              tr("Added a circle of radius %1 mm").arg(radius.value()));
}

void CommandPanel::run_arc(const ParsedCommand& command) {
    add_shape(tr("Arc"),
              geometry::make_arc(point_at(command, 0), point_at(command, 1), point_at(command, 2)),
              tr("Added an arc"));
}

void CommandPanel::run_curve(const ParsedCommand& command) {
    const Run run = run_from(command);
    add_shape(tr("Curve"), geometry::make_interpolated_curve(run.points, run.closed),
              run.closed ? tr("Added a closed curve through %1 points").arg(run.points.size())
                         : tr("Added a curve through %1 points").arg(run.points.size()));
}

void CommandPanel::run_rectangle(const ParsedCommand& command) {
    const core::Point3 corner = point_at(command, 0);
    const core::Point3 opposite = point_at(command, 1);
    add_shape(tr("Rectangle"), geometry::make_rectangle(corner, opposite),
              tr("Added a %1 × %2 mm rectangle")
                  .arg(std::abs(opposite.x - corner.x))
                  .arg(std::abs(opposite.y - corner.y)));
}

void CommandPanel::run_sphere(const ParsedCommand& command) {
    const Millimetres radius = length_at(command, 1);
    add_shape(tr("Sphere"), geometry::make_sphere(point_at(command, 0), radius),
              tr("Added a sphere of radius %1 mm").arg(radius.value()));
}

void CommandPanel::run_cylinder(const ParsedCommand& command) {
    const Millimetres radius = length_at(command, 2);
    const Millimetres height = length_at(command, 3);
    add_shape(tr("Cylinder"),
              geometry::make_cylinder(point_at(command, 0), vector_at(command, 1), radius, height),
              tr("Added a cylinder of radius %1 mm and height %2 mm")
                  .arg(radius.value())
                  .arg(height.value()));
}

void CommandPanel::run_cone(const ParsedCommand& command) {
    const Millimetres base_radius = length_at(command, 2);
    const Millimetres top_radius = length_at(command, 3);
    const Millimetres height = length_at(command, 4);
    add_shape(tr("Cone"),
              geometry::make_cone(point_at(command, 0), vector_at(command, 1), base_radius,
                                  top_radius, height),
              tr("Added a cone of radii %1 and %2 mm and height %3 mm")
                  .arg(base_radius.value())
                  .arg(top_radius.value())
                  .arg(height.value()));
}

void CommandPanel::run_torus(const ParsedCommand& command) {
    const Millimetres major = length_at(command, 2);
    const Millimetres minor = length_at(command, 3);
    add_shape(tr("Torus"),
              geometry::make_torus(point_at(command, 0), vector_at(command, 1), major, minor),
              tr("Added a torus of radii %1 and %2 mm").arg(major.value()).arg(minor.value()));
}

void CommandPanel::run_extrude(const ParsedCommand& command) {
    const auto profiles = selected_shapes(1, kAny, tr("Select one curve or more to extrude"));
    if (!profiles) {
        return;
    }
    const core::Vector3 along = vector_at(command, 0);
    std::vector<Made> made;
    made.reserve(profiles->size());
    for (const geometry::Shape& profile : *profiles) {
        made.push_back(geometry::extrude(profile, along, geometry::is_flat_closed_curve(profile)));
    }
    add_shapes(
        tr("Extrusion"), made,
        made.size() == 1 ? tr("Extruded 1 curve") : tr("Extruded %1 curves").arg(made.size()));
}

void CommandPanel::run_revolve(const ParsedCommand& command) {
    const auto profiles = selected_shapes(1, kAny, tr("Select one curve or more to revolve"));
    if (!profiles) {
        return;
    }
    const core::Point3 axis_point = point_at(command, 0);
    const core::Vector3 axis = vector_at(command, 1);
    const std::uint32_t degrees = count_at(command, 2);
    std::vector<Made> made;
    made.reserve(profiles->size());
    for (const geometry::Shape& profile : *profiles) {
        made.push_back(geometry::revolve(profile, axis_point, axis, static_cast<double>(degrees),
                                         geometry::is_flat_closed_curve(profile)));
    }
    add_shapes(tr("Revolution"), made,
               made.size() == 1 ? tr("Revolved 1 curve %1°").arg(degrees)
                                : tr("Revolved %1 curves %2°").arg(made.size()).arg(degrees));
}

void CommandPanel::run_sweep_one(const ParsedCommand& /*command*/) {
    const auto picked =
        selected_shapes(2, kAny, tr("Select the rail, then one profile or more, in that order"));
    if (!picked) {
        return;
    }
    const auto profiles = std::span{*picked}.subspan(1);
    add_shape(tr("Sweep"), geometry::sweep1(picked->front(), profiles, all_flat_closed(profiles)),
              profiles.size() == 1 ? tr("Swept 1 profile along the rail")
                                   : tr("Swept %1 profiles along the rail").arg(profiles.size()));
}

void CommandPanel::run_sweep_two(const ParsedCommand& /*command*/) {
    const auto picked =
        selected_shapes(3, 3, tr("Select the two rails, then one profile, in that order"));
    if (!picked) {
        return;
    }
    // Always a solid: the profile of a two-rail sweep is closed and flat,
    // or refused.
    add_shape(tr("Sweep"), geometry::sweep2(picked->at(0), picked->at(1), picked->at(2), true),
              tr("Swept the profile along the two rails"));
}

void CommandPanel::run_loft(const ParsedCommand& /*command*/) {
    const auto sections =
        selected_shapes(2, kAny, tr("Select two sections or more, in the order to loft them"));
    if (!sections) {
        return;
    }
    add_shape(tr("Loft"), geometry::loft(*sections, all_flat_closed(*sections)),
              tr("Lofted %1 sections").arg(sections->size()));
}

void CommandPanel::run_union(const ParsedCommand& /*command*/) {
    if (refuses_a_gem() || !selection_counts(2, kAny, tr("Select two solids or more to unite"))) {
        return;
    }
    auto result = united_result();
    if (!result) {
        return;
    }
    replace_selection_job(
        tr("Union"), *std::move(result),
        [](std::span<const JobInput> inputs, const geometry::Interrupt& interrupt) {
            return geometry::boolean_union(shapes_of(inputs), interrupt);
        },
        tr("United %1 objects").arg(document_->selection().ids().size()));
}

void CommandPanel::run_difference(const ParsedCommand& /*command*/) {
    if (refuses_a_gem() ||
        !selection_counts(2, kAny, tr("Select the target, then one tool or more, in that order"))) {
        return;
    }
    auto result = target_result();
    if (!result) {
        return;
    }
    const std::size_t tools = document_->selection().ids().size() - 1;
    replace_selection_job(
        tr("Difference"), *std::move(result),
        [](std::span<const JobInput> inputs, const geometry::Interrupt& interrupt) {
            const std::vector<geometry::Shape> shapes = shapes_of(inputs);
            return geometry::boolean_difference(shapes.front(), std::span{shapes}.subspan(1),
                                                interrupt);
        },
        tools == 1 ? tr("Took 1 tool from the target")
                   : tr("Took %1 tools from the target").arg(tools));
}

void CommandPanel::run_intersection(const ParsedCommand& /*command*/) {
    if (refuses_a_gem() || !selection_counts(2, 2, tr("Select the two solids to intersect"))) {
        return;
    }
    auto result = united_result();
    if (!result) {
        return;
    }
    replace_selection_job(
        tr("Intersection"), *std::move(result),
        [](std::span<const JobInput> inputs, const geometry::Interrupt& interrupt) {
            return geometry::boolean_intersection(inputs[0].shape, inputs[1].shape, interrupt);
        },
        tr("Intersected 2 solids"));
}

void CommandPanel::run_fillet(const ParsedCommand& command) {
    start_edge_prompt(EdgeOperation::Fillet, command);
}

void CommandPanel::run_chamfer(const ParsedCommand& command) {
    start_edge_prompt(EdgeOperation::Chamfer, command);
}

void CommandPanel::run_metal(const ParsedCommand& command) {
    const auto ids = document_->selection().ids();
    if (ids.empty()) {
        report(tr("Nothing is selected"));
        return;
    }
    if (refuses_a_gem()) {
        return;
    }
    const std::string name = text_at(command, 0);
    std::optional<core::Alloy> alloy;
    if (QString::fromStdString(name).compare(u"none"_s, Qt::CaseInsensitive) != 0) {
        const auto parsed = core::parse_alloy(name);
        if (!parsed) {
            QStringList keys;
            for (const core::AlloyFacts& each : core::kAlloys) {
                keys.append(
                    QString::fromUtf8(each.key.data(), static_cast<qsizetype>(each.key.size())));
            }
            report_error(command.arguments.at(0).column,
                         tr("No alloy is named '%1'; type one of %2, or none")
                             .arg(QString::fromStdString(name), keys.join(u", "_s)));
            return;
        }
        alloy = *parsed;
    }
    const core::ObjectRole target =
        alloy ? core::ObjectRole{core::Metal{.alloy = *alloy}} : core::ObjectRole{core::Plain{}};
    // Only the objects it changes: an edit that changes nothing would take a
    // step of the history and mark the document unsaved.
    std::vector<Edit> parts;
    parts.reserve(ids.size());
    for (const geometry::ObjectId id : ids) {
        if (selected_object(id).role != target) {
            parts.push_back(Edit::set_metal(id, alloy));
        }
    }
    if (parts.empty()) {
        report(already_cast(ids.size(), alloy));
        return;
    }
    const QString done = now_cast(parts.size(), alloy);
    // One edit, one undo step; an object on a locked layer refuses all of it.
    push(Edit::group(std::move(parts)), done);
}

void CommandPanel::run_gem(const ParsedCommand& command) {
    if (gem_choice(command)) {
        start_surface_prompt(command, &CommandPanel::place_gem);
    }
}

std::optional<CommandPanel::GemChoice> CommandPanel::gem_choice(const ParsedCommand& command,
                                                                std::size_t material_at) {
    const auto keys_of = [](const auto& table) {
        QStringList keys;
        for (const auto& each : table) {
            keys.append(
                QString::fromUtf8(each.key.data(), static_cast<qsizetype>(each.key.size())));
        }
        return keys.join(u", "_s);
    };
    const std::string typed_cut = text_at(command, 0);
    const std::optional<core::Cut> cut = core::parse_cut(typed_cut);
    if (!cut) {
        report_error(command.arguments.at(0).column,
                     tr("No cut is named '%1'; type one of %2")
                         .arg(QString::fromStdString(typed_cut), keys_of(core::kCuts)));
        return std::nullopt;
    }
    const auto size = core::parse_gem_size(text_at(command, 1));
    if (!size) {
        report_error(command.arguments.at(1).column,
                     size.error() == core::GemError::Malformed
                         ? tr("Type the size in millimetres: a diameter (6.5) or a length and a "
                              "width (7x5)")
                         : tr("A gem is %1 to %2 mm across, its length no less than its width")
                               .arg(core::GemSize::kMinimum)
                               .arg(core::GemSize::kMaximum));
        return std::nullopt;
    }
    core::GemMaterial material = core::GemMaterial::Diamond;
    if (command.arguments.size() > material_at) {
        const std::string typed_material = text_at(command, material_at);
        const std::optional<core::GemMaterial> parsed = core::parse_gem_material(typed_material);
        if (!parsed) {
            report_error(
                command.arguments.at(material_at).column,
                tr("No gem material is named '%1'; type one of %2")
                    .arg(QString::fromStdString(typed_material), keys_of(core::kGemMaterials)));
            return std::nullopt;
        }
        material = *parsed;
    }
    // A gem of the cut and the size, anywhere: a size the cut does not
    // take is refused before any point is asked for.
    const auto probe = core::Gem::make(*cut, *size, material, core::Frame::world());
    if (!probe) {
        switch (probe.error()) {
            case core::GemError::Ratio:
                report_error(command.arguments.at(1).column,
                             core::takes_one_diameter(*cut)
                                 ? tr("The %1 cut has one diameter: type one number, such as 6.5")
                                       .arg(cut_title(*cut).toLower())
                                 : tr("The %1 cut is at most %2 times as long as it is wide")
                                       .arg(cut_title(*cut).toLower())
                                       .arg(core::maximum_ratio(*cut), 0, 'g', kRatioDigits));
                return std::nullopt;
            case core::GemError::SizeOutOfRange:
                // A cut with a length and a width given one size: the width
                // its ratio gives is too small.
                report_error(command.arguments.at(1).column,
                             tr("The %1 cut is %2 times as long as it is wide, and no gem is "
                                "under %3 mm across: type a longer length, or a length and a "
                                "width")
                                 .arg(cut_title(*cut).toLower())
                                 .arg(core::standard_ratio(*cut), 0, 'g', kRatioDigits)
                                 .arg(core::GemSize::kMinimum));
                return std::nullopt;
            default:
                report(tr("No gem of that cut and size can be made"));
                return std::nullopt;
        }
    }
    return GemChoice{.cut = *cut, .size = *size, .material = material};
}

bool CommandPanel::place_gem(const ParsedCommand& command, const geometry::SurfacePoint& at) {
    const std::optional<GemChoice> choice = gem_choice(command);
    if (!choice) {
        return false;  // Checked when the command started: not reached.
    }
    const Millimetres depth =
        command.arguments.size() > 3 ? length_at(command, 3) : Millimetres{0.0};
    const core::Degrees angle =
        command.arguments.size() > 4 ? argument_at<core::Degrees>(command, 4) : core::Degrees{0.0};
    // The girdle's x starts from world +X, or +Y where the normal is so
    // near X that the part of X across it would be too short to trust.
    constexpr double kNearlyAlongX = 0.9;
    constexpr core::Vector3 kAlongX{.x = 1.0, .y = 0.0, .z = 0.0};
    constexpr core::Vector3 kAlongY{.x = 0.0, .y = 1.0, .z = 0.0};
    const core::Vector3 hint = std::abs(at.normal.x) > kNearlyAlongX ? kAlongY : kAlongX;
    const auto frame = core::Frame::on_surface(at.point, at.normal, depth, hint, angle);
    if (!frame) {
        report(tr("The point or its normal is not one a gem can sit on"));
        return false;
    }
    const auto gem = core::Gem::make(choice->cut, choice->size, choice->material, *frame);
    if (!gem) {
        report(tr("The point or its normal is not one a gem can sit on"));
        return false;
    }

    // On the Gems layer, made in the same step if the document has none:
    // the id the table will give it is known before the group is applied.
    const core::LayerTable& layers = document_->document().layers();
    const std::optional<core::LayerId> existing = known_layer(layers, StandardLayer::Gems);
    const core::LayerId layer = existing.value_or(layers.next_id());
    std::vector<Edit> parts;
    if (!existing) {
        parts.push_back(add_standard_layer(StandardLayer::Gems));
    }
    const std::string name = gem_object_name(*gem);
    auto added = Edit::add_gem(name, layer, *gem, kDisplayDeflection);
    if (!added) {
        report(translated(added.error().message));
        return false;
    }
    parts.push_back(*std::move(added));
    const QString done = tr("Added %1, %2 ct")
                             .arg(QString::fromStdString(name),
                                  QLocale().toString(core::estimate_carat(*gem).value(), 'f', 3));
    return push(parts.size() == 1 ? std::move(parts.front()) : Edit::group(std::move(parts)), done);
}

void CommandPanel::run_cutter(const ParsedCommand& /*command*/) {
    const auto ids = document_->selection().ids();
    if (ids.empty()) {
        report(tr("Nothing is selected"));
        return;
    }
    const auto plain = std::ranges::find_if(ids, [this](geometry::ObjectId id) {
        return !std::holds_alternative<core::Gem>(selected_object(id).role);
    });
    if (plain != ids.end()) {
        report(tr("'%1' is not a gem: select only gems to make their cutters")
                   .arg(QString::fromStdString(selected_object(*plain).name)));
        return;
    }

    // On the Cutters layer, made in the same step if the document has none:
    // the id the table will give it is known before the group is applied,
    // and nothing changes the table while the job runs (busy).
    const core::LayerTable& layers = document_->document().layers();
    const std::optional<core::LayerId> existing = known_layer(layers, StandardLayer::Cutters);
    const core::LayerId layer = existing.value_or(layers.next_id());
    // A gem is a value: the job takes copies, and no shape of the document.
    struct Stone {
        core::Gem gem;
        std::string name;
    };
    std::vector<Stone> stones;
    stones.reserve(ids.size());
    for (const geometry::ObjectId id : ids) {
        const geometry::Object& stone = selected_object(id);
        const auto* gem = std::get_if<core::Gem>(&stone.role);
        if (gem == nullptr) {
            return;  // Refused above, before any cutter was made.
        }
        stones.push_back({.gem = *gem, .name = stone.name});
    }
    const QString done =
        ids.size() == 1 ? tr("Added 1 cutter") : tr("Added %1 cutters").arg(ids.size());
    run_edit_job(
        tr("Cutters"), {},
        [stones = std::move(stones), layer, add_layer = !existing](
            std::span<const JobInput> /*inputs*/,
            const geometry::Interrupt& interrupt) -> std::expected<Edit, geometry::GeometryError> {
            std::vector<Edit> parts;
            if (add_layer) {
                parts.push_back(add_standard_layer(StandardLayer::Cutters));
            }
            for (std::size_t index = 0; index < stones.size(); ++index) {
                if (interrupt.stopped()) {
                    return std::unexpected(geometry::GeometryError{
                        .kind = geometry::GeometryErrorKind::Cancelled,
                        .message = core::phrase("Message", "the cutters were cancelled")});
                }
                interrupt.stage(index, stones.size());
                const Stone& stone = stones[index];
                const auto cutter = geometry::make_cutter(stone.gem, core::CutterSpec::standard());
                if (!cutter) {
                    return std::unexpected(geometry::GeometryError{
                        .kind = cutter.error().kind,
                        .message = core::Message{core::marked("Message", "No cutter for '%1': %2"),
                                                 stone.name, cutter.error().message}});
                }
                auto added = Edit::add_object(
                    tr("Cutter — %1").arg(QString::fromStdString(stone.name)).toStdString(), layer,
                    *cutter, kDisplayDeflection);
                if (!added) {
                    return std::unexpected(added.error());
                }
                parts.push_back(*std::move(added));
                interrupt.report(1.0);
            }
            // One edit, one undo step, the layer with them.
            return Edit::group(std::move(parts));
        },
        done);
}

void CommandPanel::run_head(const ParsedCommand& command) {
    const auto ids = document_->selection().ids();
    if (ids.empty()) {
        report(tr("Nothing is selected"));
        return;
    }
    const auto plain = std::ranges::find_if(ids, [this](geometry::ObjectId id) {
        return !std::holds_alternative<core::Gem>(selected_object(id).role);
    });
    if (plain != ids.end()) {
        report(tr("'%1' is not a gem: select only gems to make their heads")
                   .arg(QString::fromStdString(selected_object(*plain).name)));
        return;
    }
    const std::optional<std::uint32_t> prongs =
        command.arguments.empty() ? std::nullopt : std::optional{count_at(command, 0)};
    const std::optional<Millimetres> wire =
        command.arguments.size() > 1 ? std::optional{length_at(command, 1)} : std::nullopt;

    // Each gem's head made to its standard spec, with what was typed in
    // place of its count and wire: every refusal before the job starts.
    struct Stone {
        core::Gem gem;
        std::string name;
        core::ProngSpec spec;
        core::GalleryValues gallery;
    };
    std::vector<Stone> stones;
    stones.reserve(ids.size());
    for (const geometry::ObjectId id : ids) {
        const geometry::Object& stone = selected_object(id);
        const auto* gem = std::get_if<core::Gem>(&stone.role);
        if (gem == nullptr) {
            return;  // Refused above, before any head was made.
        }
        const auto spec = head_spec(stone.name, *gem, prongs, wire);
        if (!spec) {
            report(spec.error());
            return;
        }
        stones.push_back({.gem = *gem,
                          .name = stone.name,
                          .spec = *spec,
                          .gallery = core::standard_gallery(*spec)});
    }

    // On the Settings layer, made in the same step if the document has
    // none: the id the table will give it is known before the group is
    // applied, and nothing changes the table while the job runs (busy).
    const core::LayerTable& layers = document_->document().layers();
    const std::optional<core::LayerId> existing = known_layer(layers, StandardLayer::Settings);
    const core::LayerId layer = existing.value_or(layers.next_id());
    const QString done =
        ids.size() == 1 ? tr("Added 1 head") : tr("Added %1 heads").arg(ids.size());
    run_edit_job(
        tr("Heads"), {},
        [stones = std::move(stones), layer, add_layer = !existing](
            std::span<const JobInput> /*inputs*/,
            const geometry::Interrupt& interrupt) -> std::expected<Edit, geometry::GeometryError> {
            std::vector<Edit> parts;
            if (add_layer) {
                parts.push_back(add_standard_layer(StandardLayer::Settings));
            }
            // A stage per head, its union reporting into it (`make_head`).
            for (std::size_t index = 0; index < stones.size(); ++index) {
                const Stone& stone = stones[index];
                interrupt.stage(index, stones.size());
                const auto head =
                    geometry::make_head(stone.gem, stone.spec, stone.gallery, interrupt);
                if (!head) {
                    if (head.error().kind == geometry::GeometryErrorKind::Cancelled) {
                        return std::unexpected(head.error());
                    }
                    return std::unexpected(geometry::GeometryError{
                        .kind = head.error().kind,
                        .message = core::Message{core::marked("Message", "No head for '%1': %2"),
                                                 stone.name, head.error().message}});
                }
                auto added = Edit::add_object(
                    tr("Head — %1").arg(QString::fromStdString(stone.name)).toStdString(), layer,
                    *head, kDisplayDeflection);
                if (!added) {
                    return std::unexpected(added.error());
                }
                parts.push_back(*std::move(added));
            }
            // One edit, one undo step, the layer with them.
            return Edit::group(std::move(parts));
        },
        done);
}

std::optional<core::HaloSpec> CommandPanel::halo_spec(const ParsedCommand& command) {
    const Millimetres stone = length_at(command, 0);
    // Written so that a size that is not a number fits neither bound.
    const bool fits = stone.value() >= core::HaloSpec::kStoneMinimum &&
                      stone.value() <= core::HaloSpec::kStoneMaximum;
    if (!fits) {
        report_error(command.arguments.at(0).column,
                     tr("A halo stone is %1 to %2 mm across")
                         .arg(QLocale().toString(core::HaloSpec::kStoneMinimum),
                              QLocale().toString(core::HaloSpec::kStoneMaximum)));
        return std::nullopt;
    }
    const Millimetres gap = command.arguments.size() > 1
                                ? length_at(command, 1)
                                : Millimetres{core::HaloSpec::kStandardGap};
    const auto halo = core::HaloSpec::make(
        {.stone = stone, .centre_gap = gap, .stone_gap = gap, .depth = Millimetres{0.0}});
    if (!halo) {
        // The stone was taken above: the gap is what is refused.
        report_error(
            command.arguments.at(1).column,
            tr("A halo's gap is 0 to %1 mm").arg(QLocale().toString(core::HaloSpec::kGapMaximum)));
        return std::nullopt;
    }
    return *halo;
}

void CommandPanel::run_halo(const ParsedCommand& command) {
    if (!selection_counts(1, 1, tr("Select the one gem to set a halo about"))) {
        return;
    }
    const geometry::Object& centre_object = selected_object(document_->selection().ids().front());
    const auto* centre = std::get_if<core::Gem>(&centre_object.role);
    if (centre == nullptr) {
        report(tr("'%1' is not a gem: select the gem to set a halo about")
                   .arg(QString::fromStdString(centre_object.name)));
        return;
    }
    const std::optional<core::HaloSpec> halo = halo_spec(command);
    if (!halo) {
        return;
    }
    const Millimetres stone = halo->values().stone;
    // Where the stones go is arithmetic, here; the frame's union is the
    // job's. Every stone takes the same standard prongs.
    const auto probe = core::GemSize::diameter(stone).and_then([centre](const core::GemSize& size) {
        return core::Gem::make(core::Cut::RoundBrilliant, size, centre->material(),
                               core::Frame::world());
    });
    if (!probe) {
        report(tr("No gem of that size can be made"));  // `HaloSpec` holds a size every gem takes.
        return;
    }
    const core::ProngSpec prongs = core::ProngSpec::standard(*probe);
    const auto layout = core::halo_stations(*centre, *halo, prongs);
    if (const std::optional<QString> refused =
            halo_refusal(layout, stone, prongs, centre_object.name)) {
        report(*refused);
        return;
    }

    // On the Gems and Settings layers, each made in the same step if the
    // document has none: the ids the table will give them, in the order
    // the group adds them, are known before it is applied, and nothing
    // changes the table while the job runs (busy).
    const core::LayerTable& layers = document_->document().layers();
    const std::optional<core::LayerId> gems_existing = known_layer(layers, StandardLayer::Gems);
    const std::optional<core::LayerId> settings_existing =
        known_layer(layers, StandardLayer::Settings);
    const core::LayerId gems_layer = gems_existing.value_or(layers.next_id());
    const core::LayerId settings_layer = settings_existing.value_or(
        core::LayerId{layers.next_id().value() + (gems_existing ? 0U : 1U)});
    const std::vector<geometry::ObjectId> near = solids_near(layout->stones);
    std::vector<std::string> near_names;
    near_names.reserve(near.size());
    std::ranges::transform(near, std::back_inserter(near_names),
                           [this](geometry::ObjectId id) { return selected_object(id).name; });
    run_logged_job(
        tr("Halo"), near,
        [order =
             HaloOrder{
                 .centre = *centre,
                 .halo = *halo,
                 .prongs = prongs,
                 .stones = layout->stones,
                 .stone_name = gem_object_name(*probe),
                 .frame_name =
                     tr("Halo — %1").arg(QString::fromStdString(centre_object.name)).toStdString(),
                 .gems_layer = gems_layer,
                 .settings_layer = settings_layer,
                 .add_gems = !gems_existing,
                 .add_settings = !settings_existing,
                 .centre_name = centre_object.name,
                 .near_names = std::move(near_names)}](std::span<const JobInput> inputs,
                                                       const geometry::Interrupt& interrupt)
            -> std::expected<LoggedEdit, geometry::GeometryError> {
            auto edit = halo_edit(order, interrupt);
            if (!edit) {
                return std::unexpected(std::move(edit).error());
            }
            return halo_line(order, inputs, interrupt).transform([&edit](QString line) {
                return LoggedEdit{.edit = *std::move(edit), .done = std::move(line)};
            });
        });
}

std::expected<Edit, geometry::GeometryError> CommandPanel::halo_edit(
    const HaloOrder& order, const geometry::Interrupt& interrupt) {
    std::vector<Edit> parts;
    parts.reserve(order.stones.size() + 3);
    if (order.add_gems) {
        parts.push_back(add_standard_layer(StandardLayer::Gems));
    }
    if (order.add_settings) {
        parts.push_back(add_standard_layer(StandardLayer::Settings));
    }
    // A stage for the frame's union, one for the stones' meshes, and one for
    // each solid the stones are then looked for in (`halo_line`).
    const std::size_t stages = order.near_names.size() + 2;
    interrupt.stage(0, stages);
    const auto frame = geometry::make_halo_frame(order.centre, order.halo, order.prongs, interrupt);
    if (!frame) {
        if (frame.error().kind == geometry::GeometryErrorKind::Cancelled) {
            return std::unexpected(frame.error());
        }
        return std::unexpected(geometry::GeometryError{
            .kind = frame.error().kind,
            .message = core::Message{core::marked("Message", "No halo frame: %1"),
                                     frame.error().message}});
    }
    interrupt.stage(1, stages);
    for (std::size_t index = 0; index < order.stones.size(); ++index) {
        if (interrupt.stopped()) {
            return std::unexpected(geometry::GeometryError{
                .kind = geometry::GeometryErrorKind::Cancelled,
                .message = core::phrase("Message", "the halo was cancelled")});
        }
        auto added = Edit::add_gem(order.stone_name, order.gems_layer, order.stones[index],
                                   kDisplayDeflection);
        if (!added) {
            return std::unexpected(added.error());
        }
        parts.push_back(*std::move(added));
        interrupt.report(static_cast<double>(index + 1) / static_cast<double>(order.stones.size()));
    }
    auto added =
        Edit::add_object(order.frame_name, order.settings_layer, *frame, kDisplayDeflection);
    if (!added) {
        return std::unexpected(added.error());
    }
    parts.push_back(*std::move(added));
    // One edit, one undo step, the layers with them.
    return Edit::group(std::move(parts));
}

std::vector<geometry::ObjectId> CommandPanel::solids_near(std::span<const core::Gem> stones) const {
    core::Aabb about{.min = stones.front().frame().origin(),
                     .max = stones.front().frame().origin()};
    for (const core::Gem& stone : stones) {
        for (const core::Point3& point : points_in(stone)) {
            about.min = {.x = std::min(about.min.x, point.x),
                         .y = std::min(about.min.y, point.y),
                         .z = std::min(about.min.z, point.z)};
            about.max = {.x = std::max(about.max.x, point.x),
                         .y = std::max(about.max.y, point.y),
                         .z = std::max(about.max.z, point.z)};
        }
    }
    std::vector<geometry::ObjectId> near;
    for (const geometry::Object& object : document_->document().model().objects()) {
        const auto box = core::bounds(object.mesh);
        const bool meets = box && box->min.x <= about.max.x && about.min.x <= box->max.x &&
                           box->min.y <= about.max.y && about.min.y <= box->max.y &&
                           box->min.z <= about.max.z && about.min.z <= box->max.z;
        if (meets && core::body_role(object.role) && geometry::is_solids(object.shape)) {
            near.push_back(object.id);
        }
    }
    return near;
}

std::expected<QString, geometry::GeometryError> CommandPanel::halo_line(
    const HaloOrder& order, std::span<const JobInput> near, const geometry::Interrupt& interrupt) {
    QString done =
        tr("Added a halo of %1 stones about '%2'")
            .arg(QString::number(order.stones.size()), QString::fromStdString(order.centre_name));
    std::vector<core::Point3> points;
    for (const core::Gem& stone : order.stones) {
        std::ranges::copy(points_in(stone), std::back_inserter(points));
    }
    QStringList met;
    QStringList unknown;
    for (std::size_t index = 0; index < near.size(); ++index) {
        interrupt.stage(index + 2, near.size() + 2);
        // The kernel looks at the solid's every face for each point: only at
        // those in its box.
        std::vector<core::Point3> close;
        if (const auto box = core::bounds(near[index].mesh)) {
            std::ranges::copy_if(points, std::back_inserter(close),
                                 [&box](const core::Point3& point) { return in_box(*box, point); });
        }
        const auto inside = geometry::points_inside(near[index].shape, close, interrupt);
        const QString name = u"'%1'"_s.arg(QString::fromStdString(order.near_names[index]));
        if (!inside && inside.error().kind == geometry::GeometryErrorKind::Cancelled) {
            return std::unexpected(inside.error());
        }
        if (!inside) {
            unknown.append(name);  // The halo is made all the same.
        } else if (std::ranges::any_of(*inside, std::identity{})) {
            met.append(name);
        }
    }
    if (!met.isEmpty()) {
        done =
            tr("%1. %2").arg(done, tr("Its stones run into %1: set the halo further out, or leave "
                                      "that part out")
                                       .arg(met.join(u", "_s)));
    }
    if (!unknown.isEmpty()) {
        done = tr("%1. %2").arg(
            done,
            tr("Whether its stones run into %1 could not be told").arg(unknown.join(u", "_s)));
    }
    return done;
}

void CommandPanel::run_gems_along(const ParsedCommand& command) {
    constexpr std::size_t kGapAt = 2;
    constexpr std::size_t kMaterialAt = 3;
    constexpr std::size_t kDepthAt = 4;
    const std::optional<GemChoice> choice = gem_choice(command, kMaterialAt);
    if (!choice) {
        return;
    }
    const Millimetres gap = length_at(command, kGapAt);
    if (!(gap.value() >= 0.0)) {
        report_error(command.arguments.at(kGapAt).column,
                     tr("The gap between the girdles is 0 mm or more"));
        return;
    }
    const Millimetres depth =
        command.arguments.size() > kDepthAt ? length_at(command, kDepthAt) : Millimetres{0.0};
    if (!selection_counts(2, 2, tr("Select the object to set the gems on, then the curve"))) {
        return;
    }
    const auto ids = document_->selection().ids();
    const geometry::Object& target = selected_object(ids[0]);
    const geometry::Object& curve = selected_object(ids[1]);
    const QString order = tr("select the object to set the gems on first, then the curve");
    if (geometry::is_curve(target.shape)) {
        report(tr("'%1' is a curve: %2").arg(QString::fromStdString(target.name), order));
        return;
    }
    if (std::holds_alternative<core::Gem>(target.role)) {
        report(tr("'%1' is a gem: %2").arg(QString::fromStdString(target.name), order));
        return;
    }
    if (!geometry::is_curve(curve.shape)) {
        report(tr("'%1' is not a curve: %2").arg(QString::fromStdString(curve.name), order));
        return;
    }
    // Every stone is of the one cut, size and material: named once, here.
    const auto probe =
        core::Gem::make(choice->cut, choice->size, choice->material, core::Frame::world());
    if (!probe) {
        report(tr("No gem of that cut and size can be made"));  // `gem_choice` made one.
        return;
    }

    // On the Gems layer, made in the same step if the document has none:
    // the id the table will give it is known before the group is applied,
    // and nothing changes the table while the job runs (busy).
    const core::LayerTable& layers = document_->document().layers();
    const std::optional<core::LayerId> existing = known_layer(layers, StandardLayer::Gems);
    const core::LayerId layer = existing.value_or(layers.next_id());
    run_logged_job(tr("Gems Along"), std::array{ids[0], ids[1]},
                   [order = AlongOrder{.choice = *choice,
                                       .gap = gap,
                                       .depth = depth,
                                       .layer = layer,
                                       .add_layer = !existing,
                                       .name = gem_object_name(*probe),
                                       .target_name = target.name,
                                       .curve_name = curve.name}](
                       std::span<const JobInput> inputs, const geometry::Interrupt& interrupt) {
                       return gems_along(inputs, interrupt, order);
                   });
}

std::expected<LoggedEdit, geometry::GeometryError> CommandPanel::gems_along(
    std::span<const JobInput> inputs, const geometry::Interrupt& interrupt,
    const AlongOrder& order) {
    const auto sampled = geometry::sample_curve(inputs[1].shape, kAlongStep);
    if (!sampled) {
        return std::unexpected(sampled.error());
    }
    auto gems = spaced_row(*sampled, inputs[0].shape, order, interrupt);
    if (!gems) {
        return std::unexpected(gems.error());
    }
    std::vector<Edit> parts;
    parts.reserve(gems->size() + 1);
    if (order.add_layer) {
        parts.push_back(add_standard_layer(StandardLayer::Gems));
    }
    // A stage per gem: meshing them is most of the job.
    for (std::size_t index = 0; index < gems->size(); ++index) {
        if (interrupt.stopped()) {
            return std::unexpected(geometry::GeometryError{
                .kind = geometry::GeometryErrorKind::Cancelled,
                .message = core::phrase("Message", "the gems along a curve were cancelled")});
        }
        interrupt.stage(index, gems->size());
        auto added = Edit::add_gem(order.name, order.layer, (*gems)[index], kDisplayDeflection);
        if (!added) {
            return std::unexpected(added.error());
        }
        parts.push_back(*std::move(added));
        interrupt.report(1.0);
    }
    const QString along = QString::fromStdString(order.curve_name);
    QString done =
        gems->size() == 1
            ? tr("Added 1 gem along '%1'").arg(along)
            : tr("Added %1 gems along '%2', neighbouring girdles %3 mm apart at the nearest")
                  .arg(QString::number(gems->size()), along,
                       QLocale().toString(nearest_gap(*gems, sampled->closed), 'f', kGapDecimals));
    // One edit, one undo step, the layer with them.
    return LoggedEdit{
        .edit = parts.size() == 1 ? std::move(parts.front()) : Edit::group(std::move(parts)),
        .done = std::move(done)};
}

std::expected<std::vector<core::Gem>, geometry::GeometryError> CommandPanel::spaced_row(
    const geometry::SampledCurve& curve, const geometry::Shape& surface, const AlongOrder& order,
    const geometry::Interrupt& interrupt) {
    const QString along = QString::fromStdString(order.curve_name);
    const core::Point3 middle = middle_of(curve.points);
    const double gap = order.gap.value();
    // Spaced on the curve, the stones set on the surface (and sunk by the
    // depth) can come nearer: on a convex surface their centres draw in.
    // Each try widens the spacing by what the last one fell short.
    const double stone = order.choice.size.length().value();
    double wider = 0.0;
    for (int attempt = 0; attempt < kSpacingTries; ++attempt) {
        const std::vector<core::Station> stations = core::space_along(
            curve.points, curve.closed, order.choice.size.length(), Millimetres{gap + wider},
            [&interrupt] { return interrupt.stopped(); });
        if (interrupt.stopped()) {
            return std::unexpected(geometry::GeometryError{
                .kind = geometry::GeometryErrorKind::Cancelled,
                .message = core::phrase("Message", "the gems along a curve were cancelled")});
        }
        if (stations.empty() && attempt > 0) {
            break;  // Stones fitted at the gap, but drawn in, too few keep it.
        }
        if (stations.empty()) {
            return std::unexpected(geometry::GeometryError{
                .kind = geometry::GeometryErrorKind::InvalidArgument,
                .message = core::Message{
                    core::marked("Message", "No %1 fits along '%2' with a %3 mm gap"), order.name,
                    order.curve_name, QLocale().toString(gap).toStdString()}});
        }
        auto gems = row_along(surface, stations, middle, order, interrupt);
        if (!gems) {
            return gems;
        }
        const double nearest = nearest_gap(*gems, curve.closed);
        if (nearest >= gap - kGapSlack) {
            return gems;
        }
        wider += gap - nearest;
        // Round a loop the gaps are evened out: the same count gives the
        // same row until the spacing passes its chord, so take one stone
        // fewer at least.
        if (curve.closed && stations.size() > 1) {
            const double chord =
                std::hypot(stations[1].at.x - stations[0].at.x, stations[1].at.y - stations[0].at.y,
                           stations[1].at.z - stations[0].at.z);
            wider = std::max(wider, chord - stone - gap + (chord * kPastTheChord));
        }
    }
    return std::unexpected(geometry::GeometryError{
        .kind = geometry::GeometryErrorKind::InvalidArgument,
        .message = core::Message{
            core::marked("Message", "The stones along '%1' cannot keep a %2 mm gap on '%3'"),
            order.curve_name, QLocale().toString(gap).toStdString(), order.target_name}});
}

std::expected<std::vector<core::Gem>, geometry::GeometryError> CommandPanel::row_along(
    const geometry::Shape& surface, std::span<const core::Station> stations,
    const core::Point3& middle, const AlongOrder& order, const geometry::Interrupt& interrupt) {
    std::vector<core::Footing> nearest;
    nearest.reserve(stations.size());
    for (std::size_t index = 0; index < stations.size(); ++index) {
        if (interrupt.stopped()) {
            return std::unexpected(geometry::GeometryError{
                .kind = geometry::GeometryErrorKind::Cancelled,
                .message = core::phrase("Message", "the gems along a curve were cancelled")});
        }
        // A solid gives its outward normal whatever the side asked.
        auto found = geometry::surface_frame(surface, stations[index].at, kUp);
        if (!found) {
            return std::unexpected(geometry::GeometryError{
                .kind = found.error().kind,
                .message = core::Message{
                    core::marked("Message", "No point of '%1' for stone %2 along '%3': %4"),
                    order.target_name, index + 1, order.curve_name, found.error().message}});
        }
        nearest.push_back(
            {.point = found->point, .normal = found->face_normal, .sheet = found->sheet});
    }
    const std::vector<core::Vector3> normals =
        core::row_normals(nearest, stations, middle, geometry::kModelingTolerance);
    std::vector<core::Gem> gems;
    gems.reserve(stations.size());
    for (std::size_t index = 0; index < stations.size(); ++index) {
        // Its length along the curve: a curve that runs into the surface
        // there, or a depth that puts the stone out of reach, gives none.
        const auto gem =
            core::Frame::on_surface(nearest[index].point, normals[index], order.depth,
                                    stations[index].tangent, core::Degrees{0.0})
                .transform_error([](core::FrameError) { return core::GemError::SizeOutOfRange; })
                .and_then([&order](const core::Frame& frame) {
                    return core::Gem::make(order.choice.cut, order.choice.size,
                                           order.choice.material, frame);
                });
        if (!gem) {
            return std::unexpected(geometry::GeometryError{
                .kind = geometry::GeometryErrorKind::InvalidArgument,
                .message = core::Message{
                    core::marked("Message", "Stone %1 along '%2' cannot sit on '%3' there"),
                    index + 1, order.curve_name, order.target_name}});
        }
        gems.push_back(*gem);
    }
    return gems;
}

void CommandPanel::run_move(const ParsedCommand& command) {
    const std::size_t count = document_->selection().ids().size();
    place(core::Transform::translation(vector_at(command, 0)),
          count == 1 ? tr("Moved 1 object") : tr("Moved %1 objects").arg(count));
}

void CommandPanel::run_rotate(const ParsedCommand& command) {
    const auto centre = selection_centre();
    if (!centre) {
        report(tr("Nothing is selected"));
        return;
    }
    // By default, about the selection's centre, square to the plane of
    // the view the cursor was last in.
    const core::Point3 through = command.arguments.size() > 1 ? point_at(command, 1) : *centre;
    const core::Vector3 axis =
        command.arguments.size() > 2 ? vector_at(command, 2) : core::plane_for(last_view_).normal;
    const std::size_t count = document_->selection().ids().size();
    place(core::Transform::rotation(through, axis, argument_at<core::Degrees>(command, 0)),
          count == 1 ? tr("Rotated 1 object") : tr("Rotated %1 objects").arg(count));
}

void CommandPanel::run_scale(const ParsedCommand& command) {
    const auto centre = selection_centre();
    if (!centre) {
        report(tr("Nothing is selected"));
        return;
    }
    const std::size_t count = document_->selection().ids().size();
    place(core::Transform::scale(*centre, argument_at<double>(command, 0)),
          count == 1 ? tr("Scaled 1 object") : tr("Scaled %1 objects").arg(count));
}

std::optional<core::Point3> CommandPanel::selection_centre() const {
    const auto box = bounds_of(document_->document().model(), document_->selection().ids());
    if (!box) {
        return std::nullopt;
    }
    return centre_of(*box);
}

void CommandPanel::place(const std::expected<core::Transform, core::TransformError>& placement,
                         const QString& done) {
    const auto ids = document_->selection().ids();
    if (ids.empty()) {
        report(tr("Nothing is selected"));
        return;
    }
    if (!placement) {
        switch (placement.error()) {
            case core::TransformError::NotFinite:
                report(tr("The values must be finite"));
                return;
            case core::TransformError::NoAxis:
                report(tr("The axis direction has no length"));
                return;
            case core::TransformError::ScaleNotPositive:
                report(tr("The factor must be above 0"));
                return;
        }
        return;
    }
    auto edit = placement_edit(document_->document().model(), ids, *placement);
    if (!edit) {
        report(edit.error());
        return;
    }
    push(*std::move(edit), done);
}

const geometry::Object& CommandPanel::selected_object(geometry::ObjectId id) const {
    // The selection holds only objects of the model (DocumentController).
    const auto object = document_->document().model().object(id);
    if (!object) {
        qFatal("A selected object is not in the model");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    return object->get();
}

void CommandPanel::run_cut_gems(const ParsedCommand& /*command*/) {
    if (!selection_counts(2, kAny, tr("Select the metal, then the gems to seat in it"))) {
        return;
    }
    const auto ids = document_->selection().ids();
    seat_job(ids.front(), ids.subspan(1));
}

void CommandPanel::seat_job(geometry::ObjectId target, std::span<const geometry::ObjectId> gems) {
    const geometry::Object& metal = selected_object(target);
    if (std::holds_alternative<core::Gem>(metal.role)) {
        report(tr("'%1' is a gem: select the metal to cut first, then the gems")
                   .arg(QString::fromStdString(metal.name)));
        return;
    }
    if (!geometry::is_solids(metal.shape)) {
        report(tr("'%1' is not a solid: select the metal to cut first, then the gems")
                   .arg(QString::fromStdString(metal.name)));
        return;
    }
    const std::optional<core::BodyRole> role = core::body_role(metal.role);
    if (!role || gems.empty()) {
        qFatal("A seat is cut in a gem, or for no gems");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    // A gem is a value: the job takes copies, and of the document only the
    // target, isolated.
    std::vector<Stone> stones;
    stones.reserve(gems.size());
    for (const geometry::ObjectId id : gems) {
        const geometry::Object& stone = selected_object(id);
        const auto* gem = std::get_if<core::Gem>(&stone.role);
        if (gem == nullptr) {
            report(tr("'%1' is not a gem: select the metal first, then only gems")
                       .arg(QString::fromStdString(stone.name)));
            return;
        }
        stones.push_back({.gem = *gem, .name = stone.name});
    }
    run_logged_job(
        tr("Cut Gems"), std::array{target},
        [stones = std::move(stones), target, name = metal.name, layer = metal.layer, role = *role](
            std::span<const JobInput> inputs, const geometry::Interrupt& interrupt)
            -> std::expected<LoggedEdit, geometry::GeometryError> {
            const geometry::Shape& uncut = inputs[0].shape;
            const auto seating = seats_in(uncut, name, stones, interrupt);
            if (!seating) {
                return std::unexpected(seating.error());
            }
            auto cut = geometry::cut_seats(uncut, seating->cutting, interrupt);
            if (!cut) {
                return std::unexpected(cut.error());
            }
            auto line = detail::with_thin_metal(
                seats_line(seating->cutting.size(), seating->missing, QString::fromStdString(name)),
                uncut, QString::fromStdString(name), seating->cutting, interrupt);
            if (!line) {
                return std::unexpected(std::move(line).error());
            }
            auto addition = Edit::add_object(name, layer, *cut, kDisplayDeflection, role);
            if (!addition) {
                return std::unexpected(addition.error());
            }
            // The target is consumed (ADR013); the gems stay where they are,
            // and the cutters were never added. One group, one undo step.
            std::vector<Edit> parts;
            parts.push_back(Edit::remove_object(target));
            parts.push_back(*std::move(addition));
            return LoggedEdit{.edit = Edit::group(std::move(parts)), .done = *std::move(line)};
        });
}

bool CommandPanel::refuses_a_gem() {
    const auto ids = document_->selection().ids();
    const auto gem = std::ranges::find_if(ids, [this](geometry::ObjectId id) {
        return std::holds_alternative<core::Gem>(selected_object(id).role);
    });
    if (gem == ids.end()) {
        return false;
    }
    report(gem_refusal(selected_object(*gem)));
    return true;
}

bool CommandPanel::selection_counts(std::size_t least, std::size_t most, const QString& wanted) {
    const std::size_t count = document_->selection().ids().size();
    if (count < least || count > most) {
        report(count == 1 ? tr("%1: 1 object is selected").arg(wanted)
                          : tr("%1: %2 objects are selected").arg(wanted).arg(count));
        return false;
    }
    return true;
}

std::optional<std::vector<geometry::Shape>> CommandPanel::selected_shapes(std::size_t least,
                                                                          std::size_t most,
                                                                          const QString& wanted) {
    if (!selection_counts(least, most, wanted)) {
        return std::nullopt;
    }
    const auto ids = document_->selection().ids();
    std::vector<geometry::Shape> shapes;
    shapes.reserve(ids.size());
    std::ranges::transform(ids, std::back_inserter(shapes),
                           [this](geometry::ObjectId id) { return selected_object(id).shape; });
    return shapes;
}

void CommandPanel::run_job(QString title, std::span<const geometry::ObjectId> inputs, Job job) {
    // Copied here, on the UI thread, so that the job shares no kernel
    // object with the document (ADR024).
    std::vector<JobInput> copies;
    copies.reserve(inputs.size());
    for (const geometry::ObjectId id : inputs) {
        const auto object = document_->document().model().object(id);
        if (!object) {
            report(tr("That object no longer exists."));
            return;
        }
        auto shape = geometry::isolated(object->get().shape);
        if (!shape) {
            report(translated(shape.error().message));
            return;
        }
        copies.push_back({.id = id, .shape = *std::move(shape), .mesh = object->get().mesh});
    }
    GeometryJobs& jobs = document_->jobs();
    if (jobs.busy()) {
        report(busy_refusal(jobs.title()));
        return;
    }
    const QString started = tr("%1… (Esc cancels)").arg(title);
    // The landing runs on the UI thread, and settles the command.
    const QPointer<CommandPanel> panel{this};
    Job settling = [job = std::move(job), panel](std::span<const JobInput> given,
                                                 const geometry::Interrupt& interrupt) mutable {
        return job(given, interrupt).transform([&panel](Landing landing) -> Landing {
            return [panel, landing = std::move(landing)]() mutable {
                if (panel) {
                    panel->begin_outcome();
                }
                landing();
                if (panel) {
                    panel->own_job_ = false;
                    panel->settle(panel->changed_);
                }
            };
        });
    };
    if (!jobs.start(std::move(title), std::move(copies), std::move(settling))) {
        return;  // Never: no job runs, and `settling` is not empty.
    }
    own_job_ = true;
    report(started);
}

void CommandPanel::run_edit_job(QString title, std::span<const geometry::ObjectId> inputs,
                                EditJob make, QString done) {
    run_logged_job(
        std::move(title), inputs,
        [make = std::move(make), done = std::move(done)](
            std::span<const JobInput> given, const geometry::Interrupt& interrupt) mutable {
            return make(given, interrupt).transform([&done](Edit edit) {
                return LoggedEdit{.edit = std::move(edit), .done = done};
            });
        });
}

void CommandPanel::run_logged_job(QString title, std::span<const geometry::ObjectId> inputs,
                                  LoggedJob make) {
    // Made here, on the UI thread; the worker only copies it.
    const QPointer<CommandPanel> panel{this};
    run_job(std::move(title), inputs,
            [make = std::move(make), panel](std::span<const JobInput> given,
                                            const geometry::Interrupt& interrupt) mutable {
                return make(given, interrupt).transform([&panel](LoggedEdit made) -> Landing {
                    return [panel, made = std::move(made)]() mutable {
                        if (panel) {
                            panel->push(std::move(made.edit), made.done);
                        }
                    };
                });
            });
}

std::optional<CommandPanel::ResultBody> CommandPanel::target_result() {
    const auto selected = document_->selection().ids();
    if (selected.empty()) {
        qFatal("A boolean's target is asked for with nothing selected");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    const geometry::Object& target = selected_object(selected.front());
    // A metal plate with a hole cut is metal. A gem has no body role, and
    // its commands refuse it before they get here.
    const std::optional<core::BodyRole> role = core::body_role(target.role);
    if (!role) {
        report(gem_refusal(target));
        return std::nullopt;
    }
    return ResultBody{.name = target.name, .layer = target.layer, .role = *role};
}

std::optional<CommandPanel::ResultBody> CommandPanel::united_result() {
    const auto selected = document_->selection().ids();
    if (selected.empty()) {
        qFatal("A union's result is asked for with nothing selected");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    std::vector<core::BodyRole> roles;
    roles.reserve(selected.size());
    for (const geometry::ObjectId id : selected) {
        const geometry::Object& object = selected_object(id);
        const std::optional<core::BodyRole> role = core::body_role(object.role);
        if (!role) {
            report(gem_refusal(object));
            return std::nullopt;
        }
        roles.push_back(*role);
    }
    const auto role = core::united_role(roles);
    if (!role) {
        report(tr("Cannot make one body of %1 and %2: give them one alloy first")
                   .arg(alloy_title(role.error().first), alloy_title(role.error().second)));
        return std::nullopt;
    }
    // The union of a setting with a shank is the shank, whichever was
    // picked first: named as the first metal picked, on its layer.
    const auto metal = std::ranges::find_if(roles, [](const core::BodyRole& each) {
        return std::holds_alternative<core::Metal>(each);
    });
    const geometry::Object& named = selected_object(
        selected[static_cast<std::size_t>(metal == roles.end() ? 0 : metal - roles.begin())]);
    return ResultBody{.name = named.name, .layer = named.layer, .role = *role};
}

void CommandPanel::replace_selection_job(QString title, ResultBody result, ShapeJob make,
                                         QString done) {
    const auto selected = document_->selection().ids();
    std::vector<geometry::ObjectId> ids{selected.begin(), selected.end()};
    run_edit_job(
        std::move(title), ids,
        [make = std::move(make), ids, result = std::move(result)](
            std::span<const JobInput> inputs, const geometry::Interrupt& interrupt) mutable
            -> std::expected<Edit, geometry::GeometryError> {
            auto addition = make(inputs, interrupt).and_then([&](const geometry::Shape& made) {
                return Edit::add_object(result.name, result.layer, made, kDisplayDeflection,
                                        result.role);
            });
            if (!addition) {
                return std::unexpected(addition.error());
            }
            // The inputs are consumed (ADR013). One group, one undo step: an
            // input on a locked layer refuses all of it.
            std::vector<Edit> parts;
            parts.reserve(ids.size() + 1);
            std::ranges::transform(ids, std::back_inserter(parts), &Edit::remove_object);
            parts.push_back(*std::move(addition));
            return Edit::group(std::move(parts));
        },
        std::move(done));
}

void CommandPanel::add_shape(const QString& name,
                             const std::expected<geometry::Shape, geometry::GeometryError>& shape,
                             const QString& done) {
    auto edit = shape.and_then([this, &name](const geometry::Shape& made) {
        return Edit::add_object(name.toStdString(), document_->document().layers().current(), made,
                                kDisplayDeflection);
    });
    if (!edit) {
        report(translated(edit.error().message));
        return;
    }
    push(*std::move(edit), done);
}

void CommandPanel::add_shapes(const QString& name, std::span<const Made> shapes,
                              const QString& done) {
    std::vector<Edit> additions;
    additions.reserve(shapes.size());
    const core::LayerId layer = document_->document().layers().current();
    for (std::size_t index = 0; index < shapes.size(); ++index) {
        auto edit = shapes[index].and_then([&](const geometry::Shape& made) {
            return Edit::add_object(name.toStdString(), layer, made, kDisplayDeflection);
        });
        if (!edit) {
            // Of several, say which: the curve's place in the selection.
            const QString reason = translated(edit.error().message);
            report(shapes.size() == 1 ? reason : tr("Curve %1: %2").arg(index + 1).arg(reason));
            return;
        }
        additions.push_back(*std::move(edit));
    }
    push(additions.size() == 1 ? std::move(additions.front()) : Edit::group(std::move(additions)),
         done);
}

bool CommandPanel::push(Edit edit, const QString& done) {
    rejection_.clear();
    const bool pushed = document_->push(std::move(edit));
    report(pushed ? done : rejection_);
    return pushed;
}

void CommandPanel::report(const QString& text) {
    last_report_ = text;
    log_->appendPlainText(text);
}

void CommandPanel::note(const QString& text) { report(text); }

void CommandPanel::report_error(std::size_t column, const QString& message) {
    const qsizetype indent = kPrompt.size() + static_cast<qsizetype>(column) - 1;
    report(QString(indent, u' ') + u'^');
    report(message);
    refused_ = true;
}

}  // namespace lilivy::ui
