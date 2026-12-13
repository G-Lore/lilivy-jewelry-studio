// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/command_panel.hpp"

#include <QCursor>
#include <QEvent>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QKeyCombination>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QLocale>
#include <QObject>
#include <QPlainTextEdit>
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
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "lilivy/core/alloy.hpp"
#include "lilivy/core/camera.hpp"
#include "lilivy/core/command_line.hpp"
#include "lilivy/core/facets.hpp"
#include "lilivy/core/frame.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mat.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/pick.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/vec.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/document.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/fillet.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/sweep.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "lilivy/ui/alloy_title.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/gem_titles.hpp"
#include "lilivy/ui/layer_colours.hpp"
#include "lilivy/ui/make_child.hpp"
#include "lilivy/ui/osnap.hpp"
#include "lilivy/ui/placement.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/viewport_grid.hpp"

namespace lilivy::ui {
namespace {

using core::ArgumentKind;
using core::ArgumentSpec;
using core::Millimetres;
using core::ParsedCommand;
using geometry::Edit;
using namespace Qt::StringLiterals;

// What an echoed line starts with; a caret is indented past it.
constexpr QStringView kPrompt = u"> ";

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

ArgumentSpec optional_angle(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Angle, .optional = true};
}

/// One point or more: the last argument of a command.
ArgumentSpec points(std::string name) {
    return {.name = std::move(name), .kind = ArgumentKind::Point, .repeats = true};
}

/// The argument at `index`, which the command's spec says is a `T`; one
/// that is not is a handler registered with the wrong spec, and aborts.
template <typename T>
const T& argument_at(const ParsedCommand& command, std::size_t index) {
    if (const auto* value = std::get_if<T>(&command.arguments.at(index).value)) {
        return *value;
    }
    qFatal("The command '%s' was registered with the wrong argument kinds", command.name.c_str());
    std::unreachable();  // qFatal does not return, which MSVC cannot see.
}

Millimetres length_at(const ParsedCommand& command, std::size_t index) {
    return argument_at<Millimetres>(command, index);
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

/// Whether every one of `shapes` is a flat closed curve: what capping
/// them into a solid needs.
bool all_flat_closed(std::span<const geometry::Shape> shapes) {
    return std::ranges::all_of(shapes, &geometry::is_flat_closed_curve);
}

using Made = std::expected<geometry::Shape, geometry::GeometryError>;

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

/// What the input line shows when nothing is typed and no command waits.
QString command_placeholder() { return CommandPanel::tr("Type a command; Tab completes it"); }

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
                {text("cut"), text("size"), point("point"), optional_text("material"),
                 optional_length("depth"), optional_angle("angle")},
                &CommandPanel::run_gem);
    add_command("move", {point("vector")}, &CommandPanel::run_move);
    add_command("rotate",
                {angle("angle"), optional_point("axis point"), optional_point("axis direction")},
                &CommandPanel::run_rotate);
    add_command("scale", {number("factor")}, &CommandPanel::run_scale);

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
        if (prompt_) {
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
        if (prompt_) {
            cancel_prompt(tr("Cancelled: the selection changed"));
        }
    });
    connect(viewports_, &ViewportGrid::hovered, this, &CommandPanel::hover);
    connect(viewports_, &ViewportGrid::hover_left, viewports_, &ViewportGrid::clear_marker);
    connect(viewports_, &ViewportGrid::hover_left, this, [this] {
        last_hover_.reset();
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
        // Esc cancels a command that waits, and with something typed clears
        // the line; else it goes on to Edit > Select None.
        if (key->keyCombination() == QKeyCombination(Qt::Key_Escape) &&
            (prompt_ || !input_->text().isEmpty())) {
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
            if (prompt_) {
                input_->clear();
                draft_.clear();
                recalled_ = history_.size();
                cancel_prompt(tr("Cancelled"));
                return true;
            }
            if (input_->text().isEmpty()) {
                return false;
            }
            input_->clear();
            draft_.clear();
            recalled_ = history_.size();
            return true;
        default:
            return false;
    }
}

void CommandPanel::add_command(const std::string& name, std::vector<ArgumentSpec> arguments,
                               Handler handler) {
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
    if (prompt_) {
        cancel_prompt(tr("Cancelled"));
    }
    submit(QString(line).replace(u'\t', u' '), false);
}

std::vector<QString> CommandPanel::command_names() const {
    std::vector<QString> names;
    names.reserve(registry_.commands().size());
    std::ranges::transform(
        registry_.commands(), std::back_inserter(names),
        [](const core::CommandSpec& spec) { return QString::fromStdString(spec.name); });
    return names;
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
        report_error(parsed.error().column, QString::fromStdString(parsed.error().message));
        return;
    }
    run_or_ask(*std::move(parsed));
}

void CommandPanel::run_or_ask(core::ParsedCommand command) {
    const auto spec = registry_.spec_of(command.handler);
    if (!spec) {
        qFatal("The command '%s' has no spec", command.name.c_str());
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    Q_EMIT this->command_started(QString::fromStdString(command.name));
    // The optional arguments are never asked for: the command has defaults.
    const auto required = static_cast<std::size_t>(std::ranges::count_if(
        spec->get().arguments, [](const ArgumentSpec& argument) { return !argument.optional; }));
    if (command.arguments.size() >= required) {
        const WaitCursor busy;
        std::invoke(handlers_.at(command.handler.value()), this, command);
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
    // "centre" asks for the "Centre point"; a name that says what it is
    // ("axis point", "axis direction", "vector") stands as it is.
    QString name = QString::fromStdString(next->name);
    const bool says_what =
        name.endsWith(u"point"_s) || name.endsWith(u"direction"_s) || name.endsWith(u"vector"_s);
    if (next->kind == ArgumentKind::Point && !says_what) {
        name += u" point"_s;
    }
    QString asked;
    if (asking->command.arguments.size() >= asking->arguments.size()) {
        // One more of a repeating last argument: Enter on nothing ends it.
        asked = tr("Next %1; Enter to finish, Esc to cancel:").arg(name);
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
    const WaitCursor busy;
    std::invoke(handlers_.at(command.handler.value()), this, command);
}

void CommandPanel::answer(const QString& line) {
    ArgumentPrompt* asking = argument_prompt();
    const std::optional<core::ArgumentSpec> next = next_argument();
    if (asking == nullptr || !next) {
        return;
    }
    asking->before_click.reset();
    if (line.trimmed().isEmpty()) {
        if (asking->command.arguments.size() >= asking->arguments.size()) {
            run_prompted();  // The run of a repeating argument ends.
            return;
        }
        // No command has a default for an argument yet: ask again.
        report(tr("The %1 has no default: type it, or Esc to cancel")
                   .arg(QString::fromStdString(next->name)));
        return;
    }
    report(kPrompt.toString() + line);
    auto given = core::parse_argument(line.toStdString(), *next);
    if (!given) {
        report_error(given.error().column, QString::fromStdString(given.error().message));
        return;
    }
    asking->command.arguments.push_back(*std::move(given));
    ask_next();
}

CommandPanel::EdgePrompt* CommandPanel::edge_prompt() noexcept {
    return prompt_ ? std::get_if<EdgePrompt>(&*prompt_) : nullptr;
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
    add_shape("Box", geometry::make_box(size_x, size_y, size_z),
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
    add_shape("Line", geometry::make_line(point_at(command, 0), point_at(command, 1)),
              tr("Added a line"));
}

void CommandPanel::run_polyline(const ParsedCommand& command) {
    const Run run = run_from(command);
    add_shape("Polyline", geometry::make_polyline(run.points, run.closed),
              run.closed ? tr("Added a closed polyline of %1 points").arg(run.points.size())
                         : tr("Added a polyline of %1 points").arg(run.points.size()));
}

void CommandPanel::run_circle(const ParsedCommand& command) {
    const Millimetres radius = length_at(command, 1);
    add_shape("Circle", geometry::make_circle(point_at(command, 0), kUp, radius),
              tr("Added a circle of radius %1 mm").arg(radius.value()));
}

void CommandPanel::run_arc(const ParsedCommand& command) {
    add_shape("Arc",
              geometry::make_arc(point_at(command, 0), point_at(command, 1), point_at(command, 2)),
              tr("Added an arc"));
}

void CommandPanel::run_curve(const ParsedCommand& command) {
    const Run run = run_from(command);
    add_shape("Curve", geometry::make_interpolated_curve(run.points, run.closed),
              run.closed ? tr("Added a closed curve through %1 points").arg(run.points.size())
                         : tr("Added a curve through %1 points").arg(run.points.size()));
}

void CommandPanel::run_rectangle(const ParsedCommand& command) {
    const core::Point3 corner = point_at(command, 0);
    const core::Point3 opposite = point_at(command, 1);
    add_shape("Rectangle", geometry::make_rectangle(corner, opposite),
              tr("Added a %1 × %2 mm rectangle")
                  .arg(std::abs(opposite.x - corner.x))
                  .arg(std::abs(opposite.y - corner.y)));
}

void CommandPanel::run_sphere(const ParsedCommand& command) {
    const Millimetres radius = length_at(command, 1);
    add_shape("Sphere", geometry::make_sphere(point_at(command, 0), radius),
              tr("Added a sphere of radius %1 mm").arg(radius.value()));
}

void CommandPanel::run_cylinder(const ParsedCommand& command) {
    const Millimetres radius = length_at(command, 2);
    const Millimetres height = length_at(command, 3);
    add_shape("Cylinder",
              geometry::make_cylinder(point_at(command, 0), vector_at(command, 1), radius, height),
              tr("Added a cylinder of radius %1 mm and height %2 mm")
                  .arg(radius.value())
                  .arg(height.value()));
}

void CommandPanel::run_cone(const ParsedCommand& command) {
    const Millimetres base_radius = length_at(command, 2);
    const Millimetres top_radius = length_at(command, 3);
    const Millimetres height = length_at(command, 4);
    add_shape("Cone",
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
    add_shape("Torus",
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
        "Extrusion", made,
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
    add_shapes("Revolution", made,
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
    add_shape(
        "Sweep", geometry::sweep1(picked->front(), profiles, all_flat_closed(profiles)),
        tr("Swept %1 along the rail")
            .arg(profiles.size() == 1 ? tr("1 profile") : tr("%1 profiles").arg(profiles.size())));
}

void CommandPanel::run_sweep_two(const ParsedCommand& /*command*/) {
    const auto picked =
        selected_shapes(3, 3, tr("Select the two rails, then one profile, in that order"));
    if (!picked) {
        return;
    }
    // Always a solid: the profile of a two-rail sweep is closed and flat,
    // or refused.
    add_shape("Sweep", geometry::sweep2(picked->at(0), picked->at(1), picked->at(2), true),
              tr("Swept the profile along the two rails"));
}

void CommandPanel::run_loft(const ParsedCommand& /*command*/) {
    const auto sections =
        selected_shapes(2, kAny, tr("Select two sections or more, in the order to loft them"));
    if (!sections) {
        return;
    }
    add_shape("Loft", geometry::loft(*sections, all_flat_closed(*sections)),
              tr("Lofted %1 sections").arg(sections->size()));
}

void CommandPanel::run_union(const ParsedCommand& /*command*/) {
    if (refuses_a_gem()) {
        return;
    }
    const auto solids = selected_shapes(2, kAny, tr("Select two solids or more to unite"));
    if (!solids) {
        return;
    }
    replace_selection(geometry::boolean_union(*solids),
                      tr("United %1 objects").arg(solids->size()));
}

void CommandPanel::run_difference(const ParsedCommand& /*command*/) {
    if (refuses_a_gem()) {
        return;
    }
    const auto picked =
        selected_shapes(2, kAny, tr("Select the target, then one tool or more, in that order"));
    if (!picked) {
        return;
    }
    const auto tools = std::span{*picked}.subspan(1);
    replace_selection(
        geometry::boolean_difference(picked->front(), tools),
        tr("Took %1 from the target")
            .arg(tools.size() == 1 ? tr("1 tool") : tr("%1 tools").arg(tools.size())));
}

void CommandPanel::run_intersection(const ParsedCommand& /*command*/) {
    if (refuses_a_gem()) {
        return;
    }
    const auto solids = selected_shapes(2, 2, tr("Select the two solids to intersect"));
    if (!solids) {
        return;
    }
    replace_selection(geometry::boolean_intersection(solids->at(0), solids->at(1)),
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
    const QString what = alloy ? alloy_title(*alloy) : tr("plain");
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
        report(ids.size() == 1 ? tr("The object is already %1").arg(what)
                               : tr("The %1 objects are already %2").arg(ids.size()).arg(what));
        return;
    }
    const QString done = parts.size() == 1
                             ? tr("1 object is now %1").arg(what)
                             : tr("%1 objects are now %2").arg(parts.size()).arg(what);
    // One edit, one undo step; an object on a locked layer refuses all of it.
    push(Edit::group(std::move(parts)), done);
}

void CommandPanel::run_gem(const ParsedCommand& command) {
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
        return;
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
        return;
    }
    core::GemMaterial material = core::GemMaterial::Diamond;
    if (command.arguments.size() > 3) {
        const std::string typed_material = text_at(command, 3);
        const std::optional<core::GemMaterial> parsed = core::parse_gem_material(typed_material);
        if (!parsed) {
            report_error(
                command.arguments.at(3).column,
                tr("No gem material is named '%1'; type one of %2")
                    .arg(QString::fromStdString(typed_material), keys_of(core::kGemMaterials)));
            return;
        }
        material = *parsed;
    }
    // Table up, along world +Z, until gems sit on surfaces (ROADMAP M3, A6):
    // the depth and the angle are taken now and used from then.
    constexpr core::Vector3 kAcross{.x = 1.0, .y = 0.0, .z = 0.0};
    const auto frame = core::Frame::make(point_at(command, 2), kUp, kAcross);
    const auto gem =
        frame
            ? core::Gem::make(*cut, *size, material, *frame)
            : std::expected<core::Gem, core::GemError>{std::unexpected{core::GemError::NotFinite}};
    if (!gem) {
        switch (gem.error()) {
            case core::GemError::NotYetSupported:
                report_error(command.arguments.at(0).column,
                             tr("The %1 cut is not in the library yet; type round")
                                 .arg(cut_title(*cut).toLower()));
                return;
            case core::GemError::Ratio:
                report_error(command.arguments.at(1).column,
                             tr("The %1 cut has one diameter: type one number, such as 6.5")
                                 .arg(cut_title(*cut).toLower()));
                return;
            default:
                report(tr("The point must be finite"));
                return;
        }
    }

    // On the Gems layer, made in the same step if the document has none:
    // the id the table will give it is known before the group is applied.
    const core::LayerTable& layers = document_->document().layers();
    const std::optional<core::LayerId> existing = layers.id_of(kGemsLayer);
    const core::LayerId layer = existing.value_or(layers.next_id());
    std::vector<Edit> parts;
    if (!existing) {
        parts.push_back(Edit::add_layer(std::string{kGemsLayer}, kGemsLayerColour));
    }
    const std::string name = gem_object_name(*gem);
    auto added = Edit::add_gem(name, layer, *gem, kDisplayDeflection);
    if (!added) {
        report(QString::fromStdString(added.error().message));
        return;
    }
    parts.push_back(*std::move(added));
    QString done = tr("Added %1, %2 ct")
                       .arg(QString::fromStdString(name),
                            QLocale().toString(core::estimate_carat(*gem).value(), 'f', 3));
    if (command.arguments.size() > 4) {
        done += tr("; the depth and the angle take effect once gems sit on surfaces");
    }
    push(parts.size() == 1 ? std::move(parts.front()) : Edit::group(std::move(parts)), done);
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

void CommandPanel::start_edge_prompt(EdgeOperation operation, const ParsedCommand& command) {
    const bool rounds = operation == EdgeOperation::Fillet;
    // The size is checked before any edge is picked, as the geometry would
    // check it after: a size that can never work would cost every pick.
    const Millimetres size = length_at(command, 0);
    if (!(size >= geometry::kModelingTolerance && size <= geometry::kModelingExtent)) {
        report_error(command.arguments.at(0).column,
                     tr("The %1 must be from %2 mm to %3 mm")
                         .arg(rounds ? tr("radius") : tr("distance"))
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
                       .arg(next ? QString::fromStdString(next->name) : QString{}));
            return true;
        }
        if (!takes_a_click(*next)) {
            report(tr("Type the %1: a click gives a place, not a direction")
                       .arg(QString::fromStdString(next->name)));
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
                   .arg(QString::fromStdString(edit.error().message)));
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
    push(*std::move(edit), done);
}

void CommandPanel::cancel_prompt(const QString& why) {
    end_prompt();
    report(why);
}

void CommandPanel::end_prompt() {
    const bool was_waiting = prompt_.has_value();
    prompt_.reset();
    input_->setPlaceholderText(command_placeholder());
    show_overlay();
    viewports_->clear_marker();
    if (was_waiting) {
        Q_EMIT this->waiting_changed();
    }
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

std::optional<std::vector<geometry::Shape>> CommandPanel::selected_shapes(std::size_t least,
                                                                          std::size_t most,
                                                                          const QString& wanted) {
    const auto ids = document_->selection().ids();
    if (ids.size() < least || ids.size() > most) {
        report(ids.size() == 1 ? tr("%1: 1 object is selected").arg(wanted)
                               : tr("%1: %2 objects are selected").arg(wanted).arg(ids.size()));
        return std::nullopt;
    }
    std::vector<geometry::Shape> shapes;
    shapes.reserve(ids.size());
    std::ranges::transform(ids, std::back_inserter(shapes),
                           [this](geometry::ObjectId id) { return selected_object(id).shape; });
    return shapes;
}

void CommandPanel::replace_selection(
    const std::expected<geometry::Shape, geometry::GeometryError>& shape, const QString& done) {
    const auto ids = document_->selection().ids();
    if (ids.empty()) {
        qFatal("A selection is replaced with nothing selected");
        std::unreachable();  // qFatal does not return, which MSVC cannot see.
    }
    const geometry::Object& first = selected_object(ids.front());
    // The first input's role: a metal plate with a hole cut is metal. A gem
    // has no body role, and its commands refuse it before they get here.
    const std::optional<core::BodyRole> role = core::body_role(first.role);
    if (!role) {
        report(gem_refusal(first));
        return;
    }
    auto addition = shape.and_then([&first, &role](const geometry::Shape& made) {
        return Edit::add_object(first.name, first.layer, made, kDisplayDeflection, *role);
    });
    if (!addition) {
        report(QString::fromStdString(addition.error().message));
        return;
    }
    // The inputs are consumed (ADR013). One group, one undo step: an input
    // on a locked layer refuses all of it.
    std::vector<Edit> parts;
    parts.reserve(ids.size() + 1);
    std::ranges::transform(ids, std::back_inserter(parts), &Edit::remove_object);
    parts.push_back(*std::move(addition));
    push(Edit::group(std::move(parts)), done);
}

void CommandPanel::add_shape(const std::string& name,
                             const std::expected<geometry::Shape, geometry::GeometryError>& shape,
                             const QString& done) {
    auto edit = shape.and_then([this, &name](const geometry::Shape& made) {
        return Edit::add_object(name, document_->document().layers().current(), made,
                                kDisplayDeflection);
    });
    if (!edit) {
        report(QString::fromStdString(edit.error().message));
        return;
    }
    push(*std::move(edit), done);
}

void CommandPanel::add_shapes(const std::string& name, std::span<const Made> shapes,
                              const QString& done) {
    std::vector<Edit> additions;
    additions.reserve(shapes.size());
    const core::LayerId layer = document_->document().layers().current();
    for (std::size_t index = 0; index < shapes.size(); ++index) {
        auto edit = shapes[index].and_then([&](const geometry::Shape& made) {
            return Edit::add_object(name, layer, made, kDisplayDeflection);
        });
        if (!edit) {
            // Of several, say which: the curve's place in the selection.
            const QString reason = QString::fromStdString(edit.error().message);
            report(shapes.size() == 1 ? reason : tr("Curve %1: %2").arg(index + 1).arg(reason));
            return;
        }
        additions.push_back(*std::move(edit));
    }
    push(additions.size() == 1 ? std::move(additions.front()) : Edit::group(std::move(additions)),
         done);
}

void CommandPanel::push(Edit edit, const QString& done) {
    rejection_.clear();
    report(document_->push(std::move(edit)) ? done : rejection_);
}

void CommandPanel::report(const QString& text) { log_->appendPlainText(text); }

void CommandPanel::report_error(std::size_t column, const QString& message) {
    const qsizetype indent = kPrompt.size() + static_cast<qsizetype>(column) - 1;
    report(QString(indent, u' ') + u'^');
    report(message);
}

}  // namespace lilivy::ui
