// SPDX-License-Identifier: GPL-3.0-or-later
// The command panel's waits: for the arguments a command was typed
// without, and for the edges a fillet or a chamfer rounds. The commands
// themselves are in command_panel.cpp.
#include <QCoreApplication>
#include <QCursor>
#include <QGuiApplication>
#include <QLineEdit>
#include <QMetaObject>
#include <QObject>
#include <QString>
#include <QtGlobal>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "command_panel_internal.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/command_line.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/fillet.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/surface.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "lilivy/ui/command_catalogue.hpp"
#include "lilivy/ui/command_panel.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/language.hpp"
#include "lilivy/ui/osnap.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/viewport_grid.hpp"

namespace lilivy::ui {
namespace {

using core::ArgumentKind;
using core::ArgumentSpec;
using core::Millimetres;
using core::ParsedCommand;
using detail::argument_title;
using detail::command_placeholder;
using detail::kPrompt;
using detail::length_at;
using detail::Made;
using geometry::Edit;
using namespace Qt::StringLiterals;

/// Shows the wait cursor while it lives: commands run on the UI thread, so a
/// slow one reads as working rather than hung.
class WaitCursor final {
public:
    WaitCursor() { QGuiApplication::setOverrideCursor(QCursor(Qt::WaitCursor)); }
    ~WaitCursor() { QGuiApplication::restoreOverrideCursor(); }
    WaitCursor(const WaitCursor&) = delete;
    WaitCursor& operator=(const WaitCursor&) = delete;
    WaitCursor(WaitCursor&&) = delete;
    WaitCursor& operator=(WaitCursor&&) = delete;
};

// Whether a click answers `spec`: a point is where the click lands, but a
// direction or a vector is not a place, so it is typed.
bool takes_a_click(const ArgumentSpec& spec) {
    const std::string_view name = spec.name;
    return spec.kind == ArgumentKind::Point && !name.ends_with("direction") &&
           !name.ends_with("vector");
}

/// Every argument a command asks for, as a person calls it. A point that its
/// name does not say is one has " point" after it.
constexpr std::array kArgumentTitles{
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "alloy"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "angle"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "axis direction"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "axis point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "base point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "base radius"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "centre point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "corner point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "cut"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "degrees"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "distance"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "end point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "factor"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "from point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "gap"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "height"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "kind"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "major"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "minor"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "name"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "opposite point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "radius"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "scale"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "size"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "start point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "thickness"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "through point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "to point"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "top radius"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "vector"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "width"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "x"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "y"),
    QT_TRANSLATE_NOOP("lilivy::ui::Arguments", "z"),
};

core::Vec3 to_vec(const core::Point3& point) noexcept {
    return {.x = static_cast<float>(point.x),
            .y = static_cast<float>(point.y),
            .z = static_cast<float>(point.z)};
}

/// How far along `ray` the segment from `from` to `to` passes nearest to
/// the ray's line: the depth, in millimetres from the ray's origin, of the
/// part of the segment a click along the ray aims at.
float depth_along(const core::Ray& ray, const core::Vec3& from, const core::Vec3& to) noexcept {
    // The segment's point nearest the ray's line is `fraction` of the way
    // along it (its start if it is parallel to the ray, or no length).
    const core::Vec3 along = to - from;
    const core::Vec3 from_origin = from - ray.origin;
    const float squared = core::dot(along, along);
    const float slant = core::dot(ray.direction, along);
    const float ahead = core::dot(ray.direction, from_origin);
    const float apart = squared - (slant * slant);
    const float fraction =
        apart > 0.0F
            ? std::clamp(((slant * ahead) - core::dot(along, from_origin)) / apart, 0.0F, 1.0F)
            : 0.0F;
    return std::max(core::dot(ray.direction, from + (along * fraction) - ray.origin), 0.0F);
}

/// How much deeper than the face a click meets at `hit` an edge may lie and
/// still count as on that face. The click is within the pick tolerance of
/// the edge on the screen, so the face point it meets lies that many
/// pixels across from the edge; a face sloped up to about 63° from the
/// screen turns that into at most twice as much depth.
float depth_slack(const PickRequest& request, const core::Vec3& hit) noexcept {
    // One millimetre across the ray at the hit, in pixels.
    constexpr core::Vec3 kUpAxis{.x = 0.0F, .y = 0.0F, .z = 1.0F};
    constexpr core::Vec3 kSideAxis{.x = 0.0F, .y = 1.0F, .z = 0.0F};
    const core::Vec3 up_across = core::cross(request.ray.direction, kUpAxis);
    const core::Vec3 across = core::normalized(
        core::length(up_across) > 0.5F ? up_across : core::cross(request.ray.direction, kSideAxis));
    const core::Vec3 here = core::transform_point(request.view_projection, hit);
    const core::Vec3 there = core::transform_point(request.view_projection, hit + across);
    const float pixels = std::hypot((there.x - here.x) / 2.0F * request.width,
                                    (there.y - here.y) / 2.0F * request.height);
    const float per_pixel = pixels > 0.0F ? 1.0F / pixels : 0.0F;
    // A face at 63.4° from the screen is twice as deep as it is across.
    constexpr float kSlopeFactor = 2.0F;
    return (kSlopeFactor * kPickTolerance * per_pixel) +
           static_cast<float>(geometry::kModelingTolerance.value());
}

/// The edge of `object` a click picks while a command waits for edges.
///
/// Each drawn segment of an edge within the pick tolerance of the click on
/// the screen is a candidate, unless it lies deeper along the click's ray
/// than the nearest face of an object `document` shows, give or take
/// `depth_slack`: a face hides it. Segments, not whole edges, because one
/// edge can be both: a circle seen edge-on has its near half in front and
/// its far half behind, on the same screen line. The candidate nearest the
/// click on the screen wins; of those within half a pixel of it, as the near
/// and far edges of a side seen straight on are, the one nearest the eye.
std::optional<std::uint32_t> edge_at(const geometry::Object& object,
                                     const geometry::Document& document,
                                     const PickRequest& request) {
    std::optional<float> hit;
    for (const geometry::DisplayItem& item : document.model().visible_items(document.layers())) {
        const auto meets = core::pick_mesh(request.ray, item.mesh.get());
        if (meets && (!hit || *meets < *hit)) {
            hit = meets;
        }
    }
    const float slack =
        hit ? depth_slack(request, request.ray.origin + (request.ray.direction * *hit)) : 0.0F;
    struct Candidate {
        std::uint32_t index;
        float distance;
        float depth;
    };
    std::vector<Candidate> candidates;
    const auto& edges = object.edges.edges;
    for (std::size_t index = 0; index < edges.size(); ++index) {
        const auto& line = edges[index].points;
        for (std::size_t end = 1; end < line.size(); ++end) {
            const core::Polyline segment{.points = {line[end - 1], line[end]}};
            const float distance =
                core::screen_distance(segment, request.view_projection, request.width,
                                      request.height, request.x, request.y);
            if (distance > kPickTolerance) {
                continue;
            }
            const float depth = depth_along(request.ray, to_vec(line[end - 1]), to_vec(line[end]));
            if (hit && depth > *hit + slack) {
                continue;  // Behind a face.
            }
            candidates.push_back(Candidate{
                .index = static_cast<std::uint32_t>(index), .distance = distance, .depth = depth});
        }
    }
    if (candidates.empty()) {
        return std::nullopt;
    }
    // Screen distances closer than this are the same distance.
    constexpr float kSameDistance = 0.5F;
    const float nearest = std::ranges::min(candidates, {}, &Candidate::distance).distance;
    std::erase_if(candidates, [nearest](const Candidate& candidate) {
        return candidate.distance > nearest + kSameDistance;
    });
    return std::ranges::min(candidates, {}, &Candidate::depth).index;
}

/// A face a click meets while a command waits for points on surfaces: the
/// object's, and where on its display mesh.
struct SurfaceHit {
    geometry::ObjectId object;
    core::MeshHit hit;
};

/// The face of an object of `document` that `request`'s ray meets first,
/// of those on visible layers, if its layer is unlocked (a locked object is
/// drawn, and hides what is behind it). Gems are left out: they neither
/// take a gem nor hide the surface they sit on.
std::optional<SurfaceHit> surface_at(const geometry::Document& document,
                                     const PickRequest& request) noexcept {
    const core::LayerTable& layers = document.layers();
    std::optional<SurfaceHit> nearest;
    bool nearest_selectable = false;
    for (const geometry::Object& object : document.model().objects()) {
        if (!layers.is_visible(object.layer) || std::holds_alternative<core::Gem>(object.role)) {
            continue;
        }
        const std::optional<core::MeshHit> met = core::pick_mesh_hit(request.ray, object.mesh);
        if (met && (!nearest || met->distance < nearest->hit.distance)) {
            nearest = SurfaceHit{.object = object.id, .hit = *met};
            nearest_selectable = selectable(object, layers);
        }
    }
    if (!nearest_selectable) {
        return std::nullopt;
    }
    return nearest;
}

/// How long the line drawn along the normal under the cursor is.
constexpr double kNormalLine = 1.0;

/// The words a wait for points on surfaces asks with.
QString surface_question() { return CommandPanel::tr("Point on surface; Enter or Esc to finish:"); }

}  // namespace

QString detail::argument_title(const core::ArgumentSpec& argument) {
    const std::string_view name = argument.name;
    const bool says_what =
        name.ends_with("point") || name.ends_with("direction") || name.ends_with("vector");
    std::string english = argument.name;
    if (argument.kind == ArgumentKind::Point && !says_what) {
        english += " point";
    }
    const std::span<const char* const> titles{kArgumentTitles};
    const auto title = std::ranges::find(titles, std::string_view{english});
    return title == titles.end() ? QString{}
                                 : QCoreApplication::translate("lilivy::ui::Arguments", *title);
}

void CommandPanel::run_or_ask(core::ParsedCommand command) {
    const auto spec = registry_.spec_of(command.handler);
    if (!spec) {
        qFatal("The command '%s' has no spec", command.name.c_str());
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    // While a job runs, nothing may change the document its landing will
    // edit: refused here, before the command runs or asks for anything.
    if (document_->busy() && changes_document(command.name)) {
        report(busy_refusal(document_->jobs().title()));
        settle(false);
        return;
    }
    Q_EMIT this->command_started(QString::fromStdString(command.name));
    // The optional arguments are never asked for: the command has defaults.
    if (command.arguments.size() >= core::fewest_arguments(spec->get().arguments)) {
        execute(command);
        return;
    }
    prompt_ = ArgumentPrompt{
        .command = std::move(command), .arguments = spec->get().arguments, .before_click = {}};
    Q_EMIT this->waiting_changed();
    ask_next();
}

std::optional<core::ArgumentSpec> CommandPanel::next_argument() const {
    const ArgumentPrompt* asking = argument_prompt();
    if (asking == nullptr) {
        return std::nullopt;
    }
    const std::size_t given = asking->command.arguments.size();
    if (given < asking->arguments.size()) {
        const core::ArgumentSpec& next = asking->arguments.at(given);
        if (next.optional) {
            return std::nullopt;  // Every required one is in: the command runs.
        }
        return next;
    }
    if (!asking->arguments.empty() && asking->arguments.back().repeats) {
        return asking->arguments.back();
    }
    return std::nullopt;
}

void CommandPanel::ask_next() {
    const ArgumentPrompt* asking = argument_prompt();
    if (asking == nullptr) {
        return;
    }
    const std::optional<core::ArgumentSpec> next = next_argument();
    if (!next) {
        run_prompted();
        return;
    }
    QString name = argument_title(*next);
    QString asked;
    const std::size_t given = asking->command.arguments.size();
    if (given >= asking->arguments.size()) {
        // One more of a repeating last argument: Enter on nothing ends it,
        // once there are as many as the command takes at the least.
        asked = given >= core::fewest_arguments(asking->arguments)
                    ? tr("Next %1; Enter to finish, Esc to cancel:").arg(name)
                    : tr("Next %1; Esc to cancel:").arg(name);
    } else {
        name[0] = name[0].toUpper();
        asked = tr("%1:").arg(name);
    }
    report(asked);
    input_->setPlaceholderText(asked);
    show_overlay();
    if (!takes_a_click(*next)) {
        viewports_->clear_marker();  // No click answers this one.
    }
}

void CommandPanel::run_prompted() {
    ArgumentPrompt* asking = argument_prompt();
    if (asking == nullptr) {
        return;
    }
    const core::ParsedCommand command = std::move(asking->command);
    // The wait ends before the command runs: the edit it pushes must not
    // cancel it, and it may start a wait of its own (a fillet's edges).
    end_prompt();
    execute(command);
}

void CommandPanel::execute(const core::ParsedCommand& command) {
    begin_outcome();
    const bool others_job = own_job_;
    {
        const WaitCursor busy;
        std::invoke(handlers_.at(command.handler.value()), this, command);
    }
    if (prompt_ || (own_job_ && !others_job)) {
        return;  // It goes on, and settles when it ends.
    }
    settle(changes_document(command.name) ? changed_ : !refused_);
}

void CommandPanel::begin_outcome() {
    last_report_.clear();
    changed_ = false;
    refused_ = false;
}

void CommandPanel::settle(bool done) {
    // A copy: whoever hears it may run another command.
    const QString text = last_report_;
    Q_EMIT this->settled(text, done);
}

void CommandPanel::answer(const QString& line) {
    ArgumentPrompt* asking = argument_prompt();
    const std::optional<core::ArgumentSpec> next = next_argument();
    if (asking == nullptr || !next) {
        return;
    }
    asking->before_click.reset();
    if (line.trimmed().isEmpty()) {
        if (asking->command.arguments.size() >= core::fewest_arguments(asking->arguments)) {
            run_prompted();  // The run of a repeating argument ends.
            return;
        }
        // No command has a default for an argument yet: ask again.
        report(tr("The %1 has no default: type it, or Esc to cancel").arg(argument_title(*next)));
        return;
    }
    report(kPrompt.toString() + line);
    auto given = core::parse_argument(line.toStdString(), *next);
    if (!given) {
        report_error(given.error().column, translated(given.error().message));
        return;
    }
    asking->command.arguments.push_back(*std::move(given));
    ask_next();
}

CommandPanel::EdgePrompt* CommandPanel::edge_prompt() noexcept {
    return prompt_ ? std::get_if<EdgePrompt>(&*prompt_) : nullptr;
}

CommandPanel::SurfacePrompt* CommandPanel::surface_prompt() noexcept {
    return prompt_ ? std::get_if<SurfacePrompt>(&*prompt_) : nullptr;
}

CommandPanel::ArgumentPrompt* CommandPanel::argument_prompt() noexcept {
    return prompt_ ? std::get_if<ArgumentPrompt>(&*prompt_) : nullptr;
}

const CommandPanel::ArgumentPrompt* CommandPanel::argument_prompt() const noexcept {
    return prompt_ ? std::get_if<ArgumentPrompt>(&*prompt_) : nullptr;
}

std::optional<CommandPanel::ClickedPoint> CommandPanel::clicked_point(
    const PickRequest& request) const {
    // The order is clicked_point's doc comment, and ARCHITECTURE.md's.
    if (const auto snap = snap_at(document_->document(), request, snap_kinds_)) {
        return ClickedPoint{.point = snap->point, .snap = snap->kind};
    }
    const core::ConstructionPlane plane = core::plane_for(request.view);
    const auto on_plane = core::intersect(request.ray, plane);
    if (!on_plane) {
        return std::nullopt;
    }
    ClickedPoint clicked{.point = *on_plane, .snap = std::nullopt};
    if (grid_step_) {
        clicked.point = core::snap_to_grid(clicked.point, plane, *grid_step_);
        clicked.on_grid = true;
    }
    if (ortho_) {
        if (const std::optional<core::Point3> base = ortho_base()) {
            clicked.point = core::ortho(*base, clicked.point, plane);
            clicked.ortho = true;
        }
    }
    return clicked;
}

std::optional<core::Point3> CommandPanel::ortho_base() const {
    const ArgumentPrompt* asking = argument_prompt();
    const std::optional<core::ArgumentSpec> next = next_argument();
    // No click answers what comes next: there is no clicked point to square.
    if (asking == nullptr || asking->arguments.empty() || !next || !takes_a_click(*next)) {
        return std::nullopt;
    }
    const std::vector<core::Argument>& given = asking->command.arguments;
    for (std::size_t index = given.size(); index > 0; --index) {
        // Past the last spec, the arguments are more of a repeating last.
        const core::ArgumentSpec& spec =
            asking->arguments.at(std::min(index - 1, asking->arguments.size() - 1));
        const auto* point = std::get_if<core::Point3>(&given.at(index - 1).value);
        if (point != nullptr && takes_a_click(spec)) {
            return *point;
        }
    }
    return std::nullopt;
}

QString CommandPanel::describe(const ClickedPoint& clicked) {
    if (clicked.snap) {
        return snap_kind_name(*clicked.snap);
    }
    if (clicked.on_grid && clicked.ortho) {
        return tr("Grid, Ortho");
    }
    if (clicked.on_grid) {
        return tr("Grid");
    }
    return clicked.ortho ? tr("Ortho") : QString{};
}

void CommandPanel::hover(const PickRequest& request) {
    last_view_ = request.view;
    last_hover_ = request;
    if (surface_prompt() != nullptr) {
        hover_surface(request);
        return;
    }
    // One snap search per move, for the marker and the status bar alike.
    const std::optional<ClickedPoint> clicked = clicked_point(request);
    Q_EMIT this->pointed(clicked ? std::optional{clicked->point} : std::nullopt);
    const std::optional<core::ArgumentSpec> next = next_argument();
    if (!next || !takes_a_click(*next) || !clicked) {
        viewports_->clear_marker();
        return;
    }
    viewports_->set_marker(request.view, clicked->point, describe(*clicked));
}

void CommandPanel::hover_surface(const PickRequest& request) {
    SurfacePrompt* placing = surface_prompt();
    if (placing == nullptr) {
        return;
    }
    // The display mesh only, never the kernel: this runs on every move.
    const geometry::Document& document = document_->document();
    const std::optional<SurfaceHit> under = surface_at(document, request);
    if (!under) {
        placing->normal_line.reset();
        show_overlay();
        viewports_->clear_marker();
        Q_EMIT this->pointed(std::nullopt);
        return;
    }
    const core::Point3& at = under->hit.point;
    // Drawn on the side the eye sees, where a click puts the gem: an open
    // surface's normal is turned so (`geometry::surface_frame`), and a
    // solid's nearest face already faces the eye.
    const core::Vector3& wound = under->hit.normal;
    const double facing = (wound.x * static_cast<double>(request.ray.direction.x)) +
                          (wound.y * static_cast<double>(request.ray.direction.y)) +
                          (wound.z * static_cast<double>(request.ray.direction.z));
    const core::Vector3 normal =
        facing > 0.0 ? core::Vector3{.x = -wound.x, .y = -wound.y, .z = -wound.z} : wound;
    placing->normal_line = core::Polyline{.points = {at,
                                                     {.x = at.x + (kNormalLine * normal.x),
                                                      .y = at.y + (kNormalLine * normal.y),
                                                      .z = at.z + (kNormalLine * normal.z)}}};
    show_overlay();
    const auto object = document.model().object(under->object);
    viewports_->set_marker(request.view, at,
                           object ? QString::fromStdString(object->get().name) : QString{});
    Q_EMIT this->pointed(at);
}

void CommandPanel::hover_again() {
    if (last_hover_) {
        hover(*last_hover_);
    }
}

void CommandPanel::set_snap_kinds(core::SnapKindSet kinds) {
    snap_kinds_ = kinds;
    hover_again();
}

void CommandPanel::set_grid_snap(std::optional<core::GridStep> step) {
    grid_step_ = step;
    hover_again();
}

void CommandPanel::set_ortho(bool on) {
    ortho_ = on;
    hover_again();
}

void CommandPanel::start_edge_prompt(EdgeOperation operation, const ParsedCommand& command) {
    const bool rounds = operation == EdgeOperation::Fillet;
    // The size is checked before any edge is picked, as the geometry would
    // check it after: a size that can never work would cost every pick.
    const Millimetres size = length_at(command, 0);
    if (!(size >= geometry::kModelingTolerance && size <= geometry::kModelingExtent)) {
        report_error(command.arguments.at(0).column,
                     (rounds ? tr("The radius must be from %1 mm to %2 mm")
                             : tr("The distance must be from %1 mm to %2 mm"))
                         .arg(geometry::kModelingTolerance.value())
                         .arg(geometry::kModelingExtent.value()));
        return;
    }
    const QString wanted =
        rounds ? tr("Select one solid to fillet") : tr("Select one solid to chamfer");
    const auto selected = selected_shapes(1, 1, wanted);
    if (!selected) {
        return;
    }
    if (refuses_a_gem()) {
        return;
    }
    // As for the size: a curve or a surface could never be rounded.
    if (!geometry::is_solids(selected->front())) {
        report(tr("%1: the selected object is not a solid").arg(wanted));
        return;
    }
    prompt_ = EdgePrompt{.operation = operation,
                         .size = size,
                         .object = document_->selection().ids().front(),
                         .picked = {},
                         .before_click = {}};
    Q_EMIT this->waiting_changed();
    const QString asking = rounds ? tr("Select edges to fillet; Enter to finish, Esc to cancel")
                                  : tr("Select edges to chamfer; Enter to finish, Esc to cancel");
    report(asking);
    input_->setPlaceholderText(asking);
    show_overlay();
}

bool CommandPanel::take_click(const PickRequest& request) {
    last_view_ = request.view;
    ran_by_click_.reset();
    if (ArgumentPrompt* asking = argument_prompt()) {
        // A refused click gives nothing a double-click could take back.
        asking->before_click.reset();
        const std::optional<core::ArgumentSpec> next = next_argument();
        if (!next || next->kind != ArgumentKind::Point) {
            report(tr("Type the %1: a click gives only points")
                       .arg(next ? argument_title(*next) : QString{}));
            return true;
        }
        if (!takes_a_click(*next)) {
            report(tr("Type the %1: a click gives a place, not a direction")
                       .arg(argument_title(*next)));
            return true;
        }
        const std::optional<ClickedPoint> clicked = clicked_point(request);
        if (!clicked) {
            report(tr("The click is not on the view's construction plane"));
            return true;
        }
        ArgumentPrompt before = *asking;
        // Echoed in the form it could be typed in (to six significant
        // digits), with what it snapped to.
        QString echo =
            u"%1,%2,%3"_s.arg(clicked->point.x).arg(clicked->point.y).arg(clicked->point.z);
        if (const QString what = describe(*clicked); !what.isEmpty()) {
            echo += u" (%1)"_s.arg(what);
        }
        report(kPrompt.toString() + echo);
        asking->command.arguments.push_back(core::Argument{.value = clicked->point, .column = 1});
        asking->before_click = before.command.arguments.size();
        // The click may give the last argument, and run the command: what
        // that changes in the document is seen here, to be taken back.
        bool changed = false;
        const QMetaObject::Connection watch =
            connect(document_, &DocumentController::changed, this, [&changed] { changed = true; });
        ask_next();
        disconnect(watch);
        if (!prompt_) {
            ran_by_click_ = RunByClick{.prompt = std::move(before), .changed_document = changed};
        }
        return true;
    }
    if (surface_prompt() != nullptr) {
        take_surface_click(request);
        say_surface_answer();
        return true;
    }
    EdgePrompt* picking = edge_prompt();
    if (picking == nullptr) {
        return false;
    }
    const std::optional<std::uint32_t> nearest =
        edge_at(selected_object(picking->object), document_->document(), request);
    picking->before_click = picking->picked;
    if (!nearest) {
        report(tr("No edge of the solid is there"));
        return true;
    }
    const geometry::EdgeId id{*nearest};
    if (const auto found = std::ranges::find(picking->picked, id); found != picking->picked.end()) {
        picking->picked.erase(found);
    } else {
        picking->picked.push_back(id);
    }
    show_overlay();
    return true;
}

void CommandPanel::take_surface_click(const PickRequest& request) {
    const WaitCursor busy;  // The kernel finds the point on this thread.
    const geometry::Document& document = document_->document();
    const std::optional<SurfaceHit> under = surface_at(document, request);
    if (!under) {
        report(tr("No surface is there: click the faces of an object, or type a point"));
        return;
    }
    // The hit names an object of the model, just read.
    const auto object = document.model().object(under->object);
    if (!object) {
        return;
    }
    // The kernel's point and normal, once: the mesh lies within the
    // display deflection of the faces.
    const core::Vec3 back = request.ray.direction * -1.0F;
    const auto exact = geometry::surface_frame(object->get().shape, under->hit.point,
                                               core::Vector3{.x = static_cast<double>(back.x),
                                                             .y = static_cast<double>(back.y),
                                                             .z = static_cast<double>(back.z)});
    if (!exact) {
        report(translated(exact.error().message));
        return;
    }
    report(kPrompt.toString() + u"%1,%2,%3 (%4)"_s.arg(exact->point.x)
                                    .arg(exact->point.y)
                                    .arg(exact->point.z)
                                    .arg(QString::fromStdString(object->get().name)));
    answer_surface(*exact);
}

bool CommandPanel::withdraw_click() {
    if (ArgumentPrompt* asking = argument_prompt()) {
        if (asking->before_click) {
            auto& given = asking->command.arguments;
            given.erase(given.begin() + static_cast<std::ptrdiff_t>(*asking->before_click),
                        given.end());
            asking->before_click.reset();
            report(tr("Taken back"));
            ask_next();
        }
        return true;
    }
    if (EdgePrompt* picking = edge_prompt()) {
        picking->picked = picking->before_click;
        show_overlay();
        return true;
    }
    // While a command places on surfaces, the views make a double-click a
    // second click (`set_clicks_only`): no click is withdrawn, and if one
    // were, nothing is taken back.
    if (surface_prompt() != nullptr) {
        return true;
    }
    std::optional<RunByClick> ran = std::exchange(ran_by_click_, std::nullopt);
    if (!ran) {
        return false;
    }
    // The click ran its command: its edit is undone and the point asked
    // for again, so that a double-click, which maximises the view, adds
    // nothing.
    if (ran->changed_document) {
        document_->undo();
    }
    prompt_ = std::move(ran->prompt);
    Q_EMIT this->waiting_changed();
    report(tr("Taken back"));
    ask_next();
    return true;
}

std::span<const geometry::EdgeId> CommandPanel::picked_edges() const noexcept {
    if (!prompt_) {
        return {};
    }
    const auto* picking = std::get_if<EdgePrompt>(&*prompt_);
    if (picking == nullptr) {
        return {};
    }
    return picking->picked;
}

void CommandPanel::show_overlay() {
    std::vector<core::Polyline> lines;
    if (const EdgePrompt* picking = edge_prompt()) {
        const auto& edges = selected_object(picking->object).edges.edges;
        lines.reserve(picking->picked.size());
        std::ranges::transform(picking->picked, std::back_inserter(lines),
                               [&edges](geometry::EdgeId id) { return edges.at(id.value()); });
    } else if (const ArgumentPrompt* asking = argument_prompt(); asking != nullptr &&
                                                                 !asking->arguments.empty() &&
                                                                 asking->arguments.back().repeats) {
        // The run of points given so far, as the command will join them.
        core::Polyline so_far;
        for (const core::Argument& given : asking->command.arguments) {
            if (const auto* point = std::get_if<core::Point3>(&given.value)) {
                so_far.points.push_back(*point);
            }
        }
        lines.push_back(std::move(so_far));
    } else if (const SurfacePrompt* placing = surface_prompt();
               placing != nullptr && placing->normal_line) {
        lines.push_back(*placing->normal_line);
    }
    viewports_->set_overlay(lines);
}

void CommandPanel::finish_edge_prompt() {
    EdgePrompt* picking = edge_prompt();
    if (picking == nullptr) {
        return;
    }
    const std::size_t count = picking->picked.size();
    if (count == 0) {
        end_prompt();
        report(tr("No edge was picked: nothing changed"));
        settle(false);
        return;
    }
    const WaitCursor busy;  // The kernel rounds or bevels on this thread.
    const bool rounds = picking->operation == EdgeOperation::Fillet;
    const geometry::ObjectId object = picking->object;
    const geometry::Shape& solid = selected_object(object).shape;
    const Made made = rounds ? geometry::fillet(solid, picking->picked, picking->size)
                             : geometry::chamfer(solid, picking->picked, picking->size);
    auto edit = made.and_then([object](const geometry::Shape& shape) {
        return Edit::replace_shape(object, shape, kDisplayDeflection);
    });
    if (!edit) {
        // The command still waits, with its picks: one edge let go may be
        // all it takes.
        report(tr("%1; the edges stay picked: let one go and press Enter, or Esc to cancel")
                   .arg(translated(edit.error().message)));
        return;
    }
    QString done;
    if (rounds) {
        done = count == 1 ? tr("Filleted 1 edge") : tr("Filleted %1 edges").arg(count);
    } else {
        done = count == 1 ? tr("Chamfered 1 edge") : tr("Chamfered %1 edges").arg(count);
    }
    // The wait ends before the edit is pushed: the change the edit makes
    // must not cancel it.
    end_prompt();
    settle(push(*std::move(edit), done));
}

void CommandPanel::start_surface_prompt(const ParsedCommand& command, SurfaceHandler handler) {
    prompt_ = SurfacePrompt{.command = command, .handler = handler, .placed = 0, .normal_line = {}};
    // Two quick clicks are two points, not a double-click.
    viewports_->set_clicks_only(true);
    Q_EMIT this->waiting_changed();
    const QString asking = surface_question();
    report(asking);
    input_->setPlaceholderText(asking);
    show_overlay();
    hover_again();
}

void CommandPanel::answer_surface(const geometry::SurfacePoint& at) {
    SurfacePrompt* placing = surface_prompt();
    if (placing == nullptr) {
        return;
    }
    // The command still waits while it pushes its edit, which must not
    // cancel it: whoever hears of the change (the gumball) sees it waiting.
    const ParsedCommand command = placing->command;
    const SurfaceHandler handler = placing->handler;
    const WaitCursor busy;  // The kernel makes the result on this thread.
    answering_ = true;
    const bool placed = std::invoke(handler, this, command, at);
    answering_ = false;
    if (SurfacePrompt* still = surface_prompt(); still != nullptr && placed) {
        ++still->placed;
    }
}

void CommandPanel::say_surface_answer() {
    if (const SurfacePrompt* placing = surface_prompt()) {
        // Copies: whoever hears it may end the wait.
        const QString text = last_report_;
        const std::size_t placed = placing->placed;
        Q_EMIT this->surface_answered(text, placed);
    }
}

void CommandPanel::finish_surface_prompt() {
    const SurfacePrompt* placing = surface_prompt();
    if (placing == nullptr) {
        return;
    }
    const std::size_t placed = placing->placed;
    end_prompt();
    report(placed == 1 ? tr("Finished: 1 placed") : tr("Finished: %1 placed").arg(placed));
    settle(placed > 0);
}

void CommandPanel::cancel_prompt(const QString& why) {
    end_prompt();
    report(why);
    settle(false);
}

bool CommandPanel::end_wait() {
    if (!prompt_) {
        return false;
    }
    // What a wait for points on surfaces placed stays placed.
    if (surface_prompt() != nullptr) {
        finish_surface_prompt();
    } else {
        cancel_prompt(tr("Cancelled"));
    }
    return true;
}

void CommandPanel::end_prompt() {
    const bool was_waiting = prompt_.has_value();
    prompt_.reset();
    input_->setPlaceholderText(command_placeholder());
    show_overlay();
    viewports_->clear_marker();
    viewports_->set_clicks_only(false);
    if (was_waiting) {
        Q_EMIT this->waiting_changed();
    }
}

}  // namespace lilivy::ui
