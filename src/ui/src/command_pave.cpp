// SPDX-License-Identifier: GPL-3.0-or-later
// The pavé command of the command panel: stones packed over a region of a
// solid, their seats cut and beads of metal raised between them, in one
// job (ADR024, ADR025).

#include <QLocale>
#include <QString>
#include <QtLogging>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <expected>
#include <functional>
#include <iterator>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "command_panel_internal.hpp"
#include "lilivy/core/command_line.hpp"
#include "lilivy/core/cutter.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/message.hpp"
#include "lilivy/core/pave.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/cutter.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/setting.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/surface.hpp"
#include "lilivy/geometry/sweep.hpp"
#include "lilivy/geometry/thin_metal.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/gem_titles.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/standard_layers.hpp"

namespace lilivy::ui {

namespace {

using core::Millimetres;
using core::ParsedCommand;
using detail::kGapDecimals;
using detail::kGapSlack;
using detail::kSpacingTries;
using detail::length_at;
using geometry::Edit;
using geometry::GeometryError;
using geometry::GeometryErrorKind;

/// Where `pave`'s words are: the cut and the size first, then these.
constexpr std::size_t kSizeAt = 1;
constexpr std::size_t kGapAt = 2;
constexpr std::size_t kMaterialAt = 3;

/// The job's stages, each counting from 0 to 1: the layout (its tries),
/// the cutters and the beads, the difference, the union, and the meshes.
constexpr std::size_t kStages = 5;

/// How far behind the solid, past its bounds, a cast starts: any distance
/// does, so long as it starts outside.
constexpr double kCastMargin = 1.0;

/// What `pave` was asked for, all of it read on the UI thread: the stone
/// (its cut, size and material, at the world frame), the layout's numbers,
/// where the stones go (and whether to make the layer), what the solid's
/// result keeps of it, and the names for the log.
struct PaveOrder {
    core::Gem stone;
    core::PaveSpec spec;
    core::LayerId gems_layer;
    bool add_gems;
    geometry::ObjectId target;
    core::LayerId target_layer;
    core::BodyRole role;
    std::string stone_name;
    std::string target_name;
    std::string region_name;
};

/// The stones of one layout: each place laid out in the region's plane,
/// and the frame it was set at on the solid, in the same order.
struct Layout {
    std::vector<core::Point2> places;
    std::vector<core::Frame> frames;
    /// How many places were laid out, the ones that missed the solid too.
    std::size_t laid_out = 0;
};

GeometryError cancelled() {
    return {.kind = GeometryErrorKind::Cancelled,
            .message = core::phrase("Message", "the pavé was cancelled")};
}

/// A refusal that says `text`, a marked one, with `values` in its places.
template <typename... Values>
GeometryError refused(core::TextFor<sizeof...(Values)> text, const Values&... values) {
    return {.kind = GeometryErrorKind::InvalidArgument, .message = core::Message{text, values...}};
}

core::Vector3 scaled(const core::Vector3& vector, double factor) noexcept {
    return {.x = vector.x * factor, .y = vector.y * factor, .z = vector.z * factor};
}

double dot(const core::Vector3& lhs, const core::Vector3& rhs) noexcept {
    return (lhs.x * rhs.x) + (lhs.y * rhs.y) + (lhs.z * rhs.z);
}

core::Vector3 between(const core::Point3& from, const core::Point3& to) noexcept {
    return {.x = to.x - from.x, .y = to.y - from.y, .z = to.z - from.z};
}

core::Vec3 single(const core::Point3& point) noexcept {
    return {.x = static_cast<float>(point.x),
            .y = static_cast<float>(point.y),
            .z = static_cast<float>(point.z)};
}

/// How a place in the region's plane is cast onto the solid: from the
/// region's plane `plane` along `toward`, its normal turned to the solid,
/// starting `back` behind the place, past the solid's bounds whatever the
/// place.
struct Cast {
    core::Frame plane;
    core::Vector3 toward;
    double back;
};

/// Where the cast `cast` of `place` first meets `solid` (its shape and
/// display mesh), and the solid's outward normal there; none if it misses.
std::optional<geometry::SurfacePoint> cast_onto(const Cast& cast, const JobInput& solid,
                                                const core::Point2& place) {
    const core::Point3 at = cast.plane.place({.x = place.x, .y = place.y, .z = 0.0});
    const core::Vector3 behind = scaled(cast.toward, -cast.back);
    const core::Ray ray{
        .origin = single({.x = at.x + behind.x, .y = at.y + behind.y, .z = at.z + behind.z}),
        .direction = single({.x = cast.toward.x, .y = cast.toward.y, .z = cast.toward.z})};
    const auto hit = core::pick_mesh_hit(ray, solid.mesh);
    if (!hit) {
        return std::nullopt;
    }
    // A solid gives its outward normal whatever side is asked.
    auto exact = geometry::surface_frame(solid.shape, hit->point, scaled(cast.toward, -1.0));
    if (!exact) {
        return std::nullopt;
    }
    return *exact;
}

/// How `region` is cast onto `solid`: along its plane's normal turned to
/// the middle of the solid's display mesh. None if the mesh is empty.
std::optional<Cast> cast_of(const geometry::PlaneOutline& region, const JobInput& solid) {
    const auto box = core::bounds(solid.mesh);
    if (!box) {
        return std::nullopt;
    }
    const core::Point3 middle{.x = (box->min.x + box->max.x) / 2.0,
                              .y = (box->min.y + box->max.y) / 2.0,
                              .z = (box->min.z + box->max.z) / 2.0};
    const core::Point3& origin = region.plane.origin();
    const core::Vector3& normal = region.plane.z();
    const core::Vector3 toward =
        dot(between(origin, middle), normal) >= 0.0 ? normal : scaled(normal, -1.0);
    // Every place lies within `spread` of the plane's origin, and every
    // point of the solid within `reach` of it: started further back than
    // both, a cast starts outside the solid.
    const double spread =
        std::accumulate(region.outline.points.begin(), region.outline.points.end(), 0.0,
                        [](double furthest, const core::Point2& point) {
                            return std::max(furthest, std::hypot(point.x, point.y));
                        });
    double reach = 0.0;
    for (const core::Point3& point : solid.mesh.positions) {
        const core::Vector3 out = between(origin, point);
        reach = std::max(reach, std::sqrt(dot(out, out)));
    }
    return Cast{.plane = region.plane, .toward = toward, .back = spread + reach + kCastMargin};
}

/// The stones of `spec` laid out in `region` and cast by `cast` onto
/// `solid`, their tables flush and their girdles' x along the plane's: the
/// places that miss the solid, or where no gem can sit, left out.
Layout lay_out(const geometry::PlaneOutline& region, const Cast& cast, const JobInput& solid,
               const core::PaveSpec& spec) {
    Layout layout;
    const std::vector<core::Point2> places = core::pave_points(region.outline, spec);
    layout.laid_out = places.size();
    for (const core::Point2& place : places) {
        const auto at = cast_onto(cast, solid, place);
        if (!at) {
            continue;
        }
        const auto frame = core::Frame::on_surface(at->point, at->normal, spec.values().depth,
                                                   cast.plane.x(), core::Degrees{0.0});
        if (!frame) {
            continue;
        }
        layout.places.push_back(place);
        layout.frames.push_back(*frame);
    }
    return layout;
}

/// `layout` with only the stones `kept` names, in its order.
Layout keep_only(const Layout& layout, std::span<const std::size_t> kept) {
    Layout only{.places = {}, .frames = {}, .laid_out = layout.laid_out};
    for (const std::size_t index : kept) {
        only.places.push_back(layout.places[index]);
        only.frames.push_back(layout.frames[index]);
    }
    return only;
}

/// `order`'s spec laid out `wider` mm further apart, its margin kept: the
/// stone's standard spec at the wider gap, its beads grown to reach; none
/// past the widest gap a spec takes.
std::optional<core::PaveSpec> widened(const PaveOrder& order, double wider) {
    const core::PaveValues& asked = order.spec.values();
    auto spec = core::PaveSpec::standard(order.stone, Millimetres{asked.gap.value() + wider})
                    .and_then([&asked](const core::PaveSpec& standard) {
                        core::PaveValues values = standard.values();
                        values.margin = asked.margin;
                        return core::PaveSpec::make(values);
                    });
    if (!spec) {
        return std::nullopt;
    }
    return *spec;
}

/// A layout and the spec it was laid out to.
struct Spaced {
    Layout layout;
    core::PaveSpec spec;
};

/// The stones `order` asks for, laid out in `region` and cast by `cast`
/// onto `solid`: the first layout whose girdles all keep the gap (within
/// `kGapSlack`), each try laid out wider by what the last fell short, up to
/// `kSpacingTries`; else the layout that keeps the most once the crowded
/// stones are dropped (`core::drop_crowded`), the first of equals.
std::expected<Spaced, GeometryError> spaced_layout(const geometry::PlaneOutline& region,
                                                   const Cast& cast, const JobInput& solid,
                                                   const PaveOrder& order,
                                                   const geometry::Interrupt& interrupt) {
    const double gap = order.spec.values().gap.value();
    const Millimetres stone = order.spec.values().stone;
    const Millimetres kept_gap{std::max(gap - kGapSlack, 0.0)};
    std::optional<Spaced> best;
    double wider = 0.0;
    for (int attempt = 0; attempt < kSpacingTries; ++attempt) {
        if (interrupt.stopped()) {
            return std::unexpected(cancelled());
        }
        const std::optional<core::PaveSpec> spec =
            attempt == 0 ? std::optional{order.spec} : widened(order, wider);
        if (!spec) {
            break;  // Wider than any gap a pavé takes.
        }
        Layout layout = lay_out(region, cast, solid, *spec);
        interrupt.report(static_cast<double>(attempt + 1) / static_cast<double>(kSpacingTries));
        if (layout.laid_out == 0 && attempt == 0) {
            return std::unexpected(refused(
                core::marked("Message", "No %1 fits in '%2' with a %3 mm gap and margin"),
                order.stone_name, order.region_name, QLocale().toString(gap).toStdString()));
        }
        if (layout.frames.empty() && attempt == 0) {
            return std::unexpected(
                refused(core::marked("Message", "'%1' lies over no part of '%2'"),
                        order.region_name, order.target_name));
        }
        if (layout.frames.empty()) {
            break;  // Laid out wider, none fits.
        }
        const double nearest = core::least_gap(layout.frames, stone).value();
        if (nearest >= gap - kGapSlack) {
            return Spaced{.layout = std::move(layout), .spec = *spec};
        }
        const std::vector<std::size_t> kept = core::drop_crowded(layout.frames, stone, kept_gap);
        if (!best || kept.size() > best->layout.frames.size()) {
            best = Spaced{.layout = keep_only(layout, kept), .spec = *spec};
        }
        wider += gap - nearest;
    }
    if (!best || best->layout.frames.empty()) {
        return std::unexpected(
            refused(core::marked("Message", "The stones in '%1' cannot keep a %2 mm gap on '%3'"),
                    order.region_name, QLocale().toString(gap).toStdString(), order.target_name));
    }
    return *std::move(best);
}

/// The beads of a pavé, a point of each above the metal, and one of each in it
/// where no seat has been cut.
struct Beads {
    std::vector<geometry::Shape> shapes;
    std::vector<core::Point3> tips;
    std::vector<std::vector<core::Point3>> roots;
};

/// The beads of `spaced` between its stones, cast by `cast` onto `solid`
/// as they were, each centred on the solid's surface: the places that miss
/// it left out.
std::expected<Beads, GeometryError> beads_between(const Cast& cast, const JobInput& solid,
                                                  const Spaced& spaced) {
    Beads beads;
    const Millimetres across = spaced.spec.values().bead;
    for (const core::Point2& place : core::bead_points(spaced.layout.places, spaced.spec)) {
        const auto at = cast_onto(cast, solid, place);
        if (!at) {
            continue;
        }
        auto bead = geometry::make_bead(at->point, at->normal, across);
        if (!bead) {
            return std::unexpected(bead.error());
        }
        beads.shapes.push_back(*std::move(bead));
        const core::Vector3 up = scaled(at->normal, across.value() / 4.0);
        beads.tips.push_back(
            {.x = at->point.x + up.x, .y = at->point.y + up.y, .z = at->point.z + up.z});
        beads.roots.push_back(
            {{.x = at->point.x - up.x, .y = at->point.y - up.y, .z = at->point.z - up.z}});
    }
    return beads;
}

/// Whether every bead of `beads` stands on `metal`.
bool all_stand(const geometry::Shape& metal, const Beads& beads) {
    const auto inside = geometry::points_inside(metal, beads.tips);
    return inside && std::ranges::all_of(*inside, std::identity{});
}

/// `metal`, its seats cut, with `beads` united with it; refused, naming
/// `target`, if not every one stands on it and holds to it.
std::expected<geometry::Shape, GeometryError> raise_beads(const geometry::Shape& metal,
                                                          const Beads& beads,
                                                          const std::string& target,
                                                          const geometry::Interrupt& interrupt) {
    if (beads.shapes.empty()) {
        return metal;
    }
    // A bead that missed the metal would be a ball of its own. Each is looked
    // at before they are united: the pieces of the whole do not always tell, for
    // another bead may join two that the seats cut apart.
    const auto held = geometry::which_overlap(metal, beads.shapes, beads.roots, interrupt);
    if (!held) {
        return std::unexpected(held.error());
    }
    if (!std::ranges::all_of(*held, std::identity{})) {
        return std::unexpected(
            refused(core::marked("Message", "A bead would stand apart from '%1': nothing was set"),
                    target));
    }
    std::vector<geometry::Shape> parts;
    parts.reserve(beads.shapes.size() + 1);
    parts.push_back(metal);
    std::ranges::copy(beads.shapes, std::back_inserter(parts));
    // Exact: a bead runs well into the metal, and is not meant to touch it by
    // a hair.
    auto united = geometry::boolean_union(parts, interrupt, geometry::Contact::Exact);
    if (!united && united.error().kind != GeometryErrorKind::KernelFailure) {
        return united;
    }
    // The kernel may lose a bead, or leave it beside the metal it runs into, and
    // call what it made valid.
    if (!united || geometry::solid_count(*united) > geometry::solid_count(metal) ||
        !all_stand(*united, beads)) {
        return std::unexpected(refused(
            core::marked("Message",
                         "Not every bead came out on '%1': try a wider gap between the stones"),
            target));
    }
    return united;
}

/// The line the log gives for `count` stones set in `target`, `dropped` of
/// those laid out left out, their nearest girdles `nearest` mm apart.
QString paved_line(std::size_t count, std::size_t dropped, const QString& target,
                   Millimetres nearest) {
    const QString set =
        count == 1 ? CommandPanel::tr("Set 1 stone in '%1'").arg(target)
                   : CommandPanel::tr("Set %1 stones in '%2'").arg(QString::number(count), target);
    const QString left = dropped == 1
                             ? CommandPanel::tr("1 dropped")
                             : CommandPanel::tr("%1 dropped").arg(QString::number(dropped));
    if (count == 1) {
        return CommandPanel::tr("%1, %2").arg(set, left);
    }
    return CommandPanel::tr("%1, %2, neighbouring girdles %3 mm apart at the nearest")
        .arg(set, left, QLocale().toString(nearest.value(), 'f', kGapDecimals));
}

/// The edit a `pave` job makes on the worker from `inputs`, the solid and
/// the region's curve, isolated, and the log's line.
std::expected<LoggedEdit, GeometryError> pave(std::span<const JobInput> inputs,
                                              const geometry::Interrupt& interrupt,
                                              const PaveOrder& order) {
    const JobInput& solid = inputs[0];
    const QString target = QString::fromStdString(order.target_name);
    interrupt.stage(0, kStages);
    const auto region = geometry::plane_outline(inputs[1].shape);
    if (!region) {
        return std::unexpected(refused(core::marked("Message", "'%1' outlines no region: %2"),
                                       order.region_name, region.error().message));
    }
    const std::optional<Cast> cast = cast_of(*region, solid);
    if (!cast) {
        return std::unexpected(
            refused(core::marked("Message", "'%1' has no faces"), order.target_name));
    }
    const auto spaced = spaced_layout(*region, *cast, solid, order, interrupt);
    if (!spaced) {
        return std::unexpected(spaced.error());
    }

    interrupt.stage(1, kStages);
    std::vector<core::Gem> stones;
    std::vector<geometry::Seat> seats;
    stones.reserve(spaced->layout.frames.size());
    seats.reserve(spaced->layout.frames.size());
    for (const core::Frame& frame : spaced->layout.frames) {
        if (interrupt.stopped()) {
            return std::unexpected(cancelled());
        }
        const auto gem =
            core::Gem::make(order.stone.cut(), order.stone.size(), order.stone.material(), frame);
        if (!gem) {
            return std::unexpected(refused(
                core::marked("Message", "A stone cannot sit on '%1' there"), order.target_name));
        }
        auto seat = geometry::make_seat(*gem, core::CutterSpec::standard());
        if (!seat) {
            return std::unexpected(seat.error());
        }
        stones.push_back(*gem);
        seats.push_back(*std::move(seat));
    }
    auto beads = beads_between(*cast, solid, *spaced);
    if (!beads) {
        return std::unexpected(beads.error());
    }

    interrupt.stage(2, kStages);
    auto seated = geometry::cut_seats(solid.shape, seats, interrupt);
    if (!seated) {
        return std::unexpected(seated.error());
    }
    interrupt.stage(3, kStages);
    auto result = raise_beads(*seated, *beads, order.target_name, interrupt);
    if (!result) {
        return std::unexpected(result.error());
    }

    interrupt.stage(4, kStages);
    std::vector<Edit> parts;
    parts.reserve(stones.size() + 3);
    if (order.add_gems) {
        parts.push_back(add_standard_layer(StandardLayer::Gems));
    }
    auto addition = Edit::add_object(order.target_name, order.target_layer, *result,
                                     kDisplayDeflection, order.role);
    if (!addition) {
        return std::unexpected(addition.error());
    }
    // The solid is consumed (ADR013): its result takes its place.
    parts.push_back(Edit::remove_object(order.target));
    parts.push_back(*std::move(addition));
    for (std::size_t index = 0; index < stones.size(); ++index) {
        if (interrupt.stopped()) {
            return std::unexpected(cancelled());
        }
        auto added =
            Edit::add_gem(order.stone_name, order.gems_layer, stones[index], kDisplayDeflection);
        if (!added) {
            return std::unexpected(added.error());
        }
        parts.push_back(*std::move(added));
        interrupt.report(static_cast<double>(index + 1) / static_cast<double>(stones.size()));
    }
    const QString done =
        paved_line(stones.size(), spaced->layout.laid_out - stones.size(), target,
                   core::least_gap(spaced->layout.frames, order.spec.values().stone));
    // One edit, one undo step, the layer with it.
    return detail::with_thin_metal(done, solid.shape, target, seats, interrupt)
        .transform([&parts](QString line) {
            return LoggedEdit{.edit = Edit::group(std::move(parts)), .done = std::move(line)};
        });
}

}  // namespace

std::expected<QString, GeometryError> detail::with_thin_metal(
    const QString& done, const geometry::Shape& metal, const QString& name,
    std::span<const geometry::Seat> seats, const geometry::Interrupt& interrupt) {
    using Where = geometry::ThinMetal::Where;
    const auto found = geometry::thinnest_metal(metal, seats, geometry::kLeastMetal, interrupt);
    if (!found && found.error().kind == GeometryErrorKind::Cancelled) {
        return std::unexpected(found.error());
    }
    if (!found) {
        return CommandPanel::tr("%1. %2").arg(
            done, CommandPanel::tr("How thin the metal beside the seats is could not be measured"));
    }
    const std::optional<geometry::ThinMetal>& thin = *found;
    if (!thin) {
        return done;
    }
    const QLocale locale;
    const QString least = locale.toString(geometry::kLeastMetal.value());
    // Rounded up, so that the stones moved by what is said keep it.
    constexpr double kHundredths = 100.0;
    const double short_of = geometry::kLeastMetal.value() - thin->thickness.value();
    const QString further = locale.toString(std::ceil(short_of * kHundredths) / kHundredths);
    const QString wrong =
        thin->where == Where::BetweenSeats
            ? CommandPanel::tr(
                  "The metal between two seats is thinner than %1 mm, too thin to "
                  "make: set the stones at least %2 mm further apart")
                  .arg(least, further)
            : CommandPanel::tr(
                  "The metal between a seat and a side of '%1' is thinner than %2 mm, "
                  "too thin to make: move the stone at least %3 mm away from it")
                  .arg(name, least, further);
    return CommandPanel::tr("%1. %2").arg(done, wrong);
}

void CommandPanel::run_pave(const ParsedCommand& command) {
    const std::optional<GemChoice> choice = gem_choice(command, kMaterialAt);
    if (!choice) {
        return;
    }
    const Millimetres gap = length_at(command, kGapAt);
    // Written so that a gap that is not a number is out of range too.
    const bool in_range = gap.value() >= 0.0 && gap.value() <= core::PaveSpec::kGapMaximum;
    if (!in_range) {
        report_error(
            command.arguments.at(kGapAt).column,
            tr("The gap between the girdles is 0 to %1 mm").arg(core::PaveSpec::kGapMaximum));
        return;
    }
    if (!selection_counts(2, 2, tr("Select the object to set the stones in, then the region"))) {
        return;
    }
    const auto ids = document_->selection().ids();
    const geometry::Object& target = selected_object(ids[0]);
    const geometry::Object& region = selected_object(ids[1]);
    const QString wanted =
        tr("select the object to set the stones in first, then a flat closed "
           "curve that outlines the region");
    if (std::holds_alternative<core::Gem>(target.role)) {
        report(tr("'%1' is a gem: %2").arg(QString::fromStdString(target.name), wanted));
        return;
    }
    if (!geometry::is_solids(target.shape)) {
        report(tr("'%1' is not a solid: %2").arg(QString::fromStdString(target.name), wanted));
        return;
    }
    if (!geometry::is_flat_closed_curve(region.shape)) {
        report(tr("'%1' is not a flat closed curve: %2")
                   .arg(QString::fromStdString(region.name), wanted));
        return;
    }
    // Every stone is of the one cut, size and material: named once, here.
    const auto stone =
        core::Gem::make(choice->cut, choice->size, choice->material, core::Frame::world());
    if (!stone) {
        report(tr("No gem of that cut and size can be made"));  // `gem_choice` made one.
        return;
    }
    const auto spec = core::PaveSpec::standard(*stone, gap);
    if (!spec) {
        // The gap is in range: the stone is not.
        report_error(command.arguments.at(kSizeAt).column, tr("A pavé stone is %1 to %2 mm across")
                                                               .arg(core::PaveSpec::kStoneMinimum)
                                                               .arg(core::PaveSpec::kStoneMaximum));
        return;
    }
    const std::optional<core::BodyRole> role = core::body_role(target.role);
    if (!role) {
        qFatal("A gem was not refused as the pavé's target");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }

    // On the Gems layer, made in the same step if the document has none:
    // the id the table will give it is known before the group is applied,
    // and nothing changes the table while the job runs (busy).
    const core::LayerTable& layers = document_->document().layers();
    const std::optional<core::LayerId> existing = known_layer(layers, StandardLayer::Gems);
    run_logged_job(tr("Pavé"), std::array{ids[0], ids[1]},
                   [order = PaveOrder{.stone = *stone,
                                      .spec = *spec,
                                      .gems_layer = existing.value_or(layers.next_id()),
                                      .add_gems = !existing,
                                      .target = target.id,
                                      .target_layer = target.layer,
                                      .role = *role,
                                      .stone_name = gem_object_name(*stone),
                                      .target_name = target.name,
                                      .region_name = region.name}](
                       std::span<const JobInput> inputs, const geometry::Interrupt& interrupt) {
                       return pave(inputs, interrupt, order);
                   });
}

}  // namespace lilivy::ui
