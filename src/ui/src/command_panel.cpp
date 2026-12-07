// SPDX-License-Identifier: GPL-3.0-or-later
#include "lilivy/ui/command_panel.hpp"

#include <QEvent>
#include <QFont>
#include <QFontDatabase>
#include <QKeyCombination>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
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

#include "lilivy/core/command_line.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/geometry/boolean.hpp"
#include "lilivy/geometry/box.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/primitives.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/sweep.hpp"
#include "lilivy/geometry/tolerance.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/layer_colours.hpp"
#include "lilivy/ui/make_child.hpp"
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

// How closely an added shape's triangles and edges follow it.
constexpr Millimetres kDeflection{0.01};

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
    add_command("cylinder", {point("base"), point("axis"), length("radius"), length("height")},
                &CommandPanel::run_cylinder);
    add_command("cone",
                {point("base"), point("axis"), length("base radius"), length("top radius"),
                 length("height")},
                &CommandPanel::run_cone);
    add_command("torus", {point("centre"), point("axis"), length("major"), length("minor")},
                &CommandPanel::run_torus);
    add_command("extrude", {point("vector")}, &CommandPanel::run_extrude);
    add_command("revolve", {point("axis point"), point("axis"), count("degrees")},
                &CommandPanel::run_revolve);
    add_command("sweep one", {}, &CommandPanel::run_sweep_one);
    add_command("sweep two", {}, &CommandPanel::run_sweep_two);
    add_command("loft", {}, &CommandPanel::run_loft);
    add_command("union", {}, &CommandPanel::run_union);
    add_command("difference", {}, &CommandPanel::run_difference);
    add_command("intersection", {}, &CommandPanel::run_intersection);

    const QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    log_->setObjectName(u"command_log"_s);
    log_->setReadOnly(true);
    log_->setFont(fixed);
    log_->setFocusPolicy(Qt::NoFocus);
    input_->setObjectName(u"command_input"_s);
    input_->setFont(fixed);
    input_->setPlaceholderText(tr("Type a command; Tab completes it"));
    input_->installEventFilter(this);

    auto& column = make_child<QVBoxLayout>(*this);
    setLayout(&column);
    column.addWidget(log_);
    column.addWidget(input_);
    setFocusProxy(input_);

    connect(input_, &QLineEdit::returnPressed, this, &CommandPanel::entered);
    connect(document_, &DocumentController::rejected, this,
            [this](const QString& reason) { rejection_ = reason; });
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
        // Esc with something typed clears the line; on an empty line it
        // goes on to Edit > Select None.
        if (key->keyCombination() == QKeyCombination(Qt::Key_Escape) && !input_->text().isEmpty()) {
            event->accept();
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
    // A tab (pasted in) is a space: one column wide, as the caret counts it.
    const QString line = input_->text().replace(u'\t', u' ');
    input_->clear();
    draft_.clear();
    if (line.trimmed().isEmpty()) {
        recalled_ = history_.size();
        return;
    }
    if (history_.empty() || history_.back() != line) {
        history_.push_back(line);
    }
    recalled_ = history_.size();

    report(kPrompt.toString() + line);
    const auto parsed = registry_.parse(line.toStdString());
    if (!parsed) {
        report_error(parsed.error().column, QString::fromStdString(parsed.error().message));
        return;
    }
    std::invoke(handlers_.at(parsed->handler.value()), this, *parsed);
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
    const auto solids = selected_shapes(2, kAny, tr("Select two solids or more to unite"));
    if (!solids) {
        return;
    }
    replace_selection(geometry::boolean_union(*solids),
                      tr("United %1 objects").arg(solids->size()));
}

void CommandPanel::run_difference(const ParsedCommand& /*command*/) {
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
    const auto solids = selected_shapes(2, 2, tr("Select the two solids to intersect"));
    if (!solids) {
        return;
    }
    replace_selection(geometry::boolean_intersection(solids->at(0), solids->at(1)),
                      tr("Intersected 2 solids"));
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
    auto addition = shape.and_then([&first](const geometry::Shape& made) {
        return Edit::add_object(first.name, first.layer, made, kDeflection);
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
        return Edit::add_object(name, document_->document().layers().current(), made, kDeflection);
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
            return Edit::add_object(name, layer, made, kDeflection);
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
