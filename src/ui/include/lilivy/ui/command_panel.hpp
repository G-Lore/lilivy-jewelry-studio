// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QWidget>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "lilivy/core/camera.hpp"
#include "lilivy/core/command_line.hpp"
#include "lilivy/core/gem.hpp"
#include "lilivy/core/gem_material.hpp"
#include "lilivy/core/layer.hpp"
#include "lilivy/core/mesh.hpp"
#include "lilivy/core/ring_profile.hpp"
#include "lilivy/core/ring_size.hpp"
#include "lilivy/core/role.hpp"
#include "lilivy/core/setting.hpp"
#include "lilivy/core/snap.hpp"
#include "lilivy/core/spacing.hpp"
#include "lilivy/core/transform.hpp"
#include "lilivy/core/units.hpp"
#include "lilivy/core/wireframe.hpp"
#include "lilivy/geometry/curves.hpp"
#include "lilivy/geometry/edit.hpp"
#include "lilivy/geometry/error.hpp"
#include "lilivy/geometry/fillet.hpp"
#include "lilivy/geometry/interrupt.hpp"
#include "lilivy/geometry/model.hpp"
#include "lilivy/geometry/shape.hpp"
#include "lilivy/geometry/surface.hpp"
#include "lilivy/ui/document_controller.hpp"
#include "lilivy/ui/geometry_jobs.hpp"
#include "lilivy/ui/render_batch.hpp"
#include "lilivy/ui/selection.hpp"
#include "lilivy/ui/studio_settings.hpp"
#include "lilivy/ui/viewport_grid.hpp"

class QEvent;
class QLineEdit;
class QPlainTextEdit;

namespace lilivy::ui {

/// What a job lands that tells the log what it found out as it ran: its one
/// edit, and the line the log gives.
struct LoggedEdit {
    geometry::Edit edit;
    QString done;
};

/// The Command dock's content: a line to type commands into (object name
/// `command_input`) above a read-only log of what was typed and what came
/// of it (`command_log`).
///
/// Enter runs the line. Up and Down step through the lines entered before;
/// Tab completes a command's name, or lists the names it could become;
/// with nothing to complete, it moves the focus on as anywhere else. Esc
/// clears what is typed; on an empty line it is the window's Esc (`escape`:
/// a running job is cancelled, else nothing is selected). Del on
/// an empty line, while no command waits, is Edit > Delete. The
/// Edit menu's undo and redo keys act on the document, not on the line.
/// Every edit a command makes goes through the document's undo stack, like
/// any other. An error is logged under the line, with a caret at its
/// column.
///
/// The commands: `box <x> <y> <z>`, `undo`, `redo`, `layer new <name>`,
/// `layer current <name>`, `zoom extents`, `view four`, `view perspective`,
/// `view top`, `view front` and `view right` (the layout of the view area:
/// `ViewportGrid::set_maximised`), `delete` (the selected objects,
/// as one undo step), `select all` and `select none`. A unique prefix of each word
/// will do (`z e`), and lengths are in millimetres, with an optional `mm`.
///
/// The sweeps take the selected curves, in the order they were picked, and
/// keep them: `extrude <vector>` and `revolve <axis point> <axis>
/// <degrees>` each selected curve, `sweep one` takes a rail and then its
/// profiles, `sweep two` two rails and then one profile, and `loft` its
/// sections in order. A result is a solid where its profiles or sections
/// are closed curves that lie flat, and a surface otherwise; the profile of
/// `sweep two` must be closed and flat, so it always makes a solid. Results
/// go on the current layer, several as one undo step, and a refusal among
/// several names the curve by its place in the selection. Too few objects
/// selected, or too many, is logged as what the command wanted.
///
/// `fillet <radius>` and `chamfer <distance>` take one selected solid, a
/// size from the modeling tolerance to the modeling extent, and then wait
/// for its edges: the panel says so, and a click in any view picks the
/// edge of that solid nearest the click, within `kPickTolerance` pixels,
/// that no face hides (of two the same distance away, the nearer the
/// eye), or lets it go if it was picked. The picked edges are drawn over
/// the scene (`ViewportGrid::set_overlay`). Enter on an empty line rounds
/// or bevels them, in place, as one undo step (`Edit::replace_shape`: the
/// solid keeps its id, name and layer); if the geometry refuses them, the
/// command says why and keeps waiting, its picks kept. Esc
/// cancels, and so does any change to the document or the selection,
/// which leave the document as it was. While a command waits, a typed
/// line runs nothing, and the main window hands every click in a view to
/// the panel (`take_click`) rather than to the selection.
///
/// `metal <alloy>` casts the selected objects in an alloy, by its key
/// (`18k-yellow`, in either case; `core::kAlloys`), or makes them plain
/// with `none`, as one undo step (`Edit::set_metal`) of the objects it
/// changes, and none if it changes none. A role is not geometry: the
/// objects keep their shapes and revisions. Any object may take one; only
/// a solid has a casting weight (`PropertiesPanel`).
///
/// `gem <cut> <size> [<material>] [<depth>] [<angle>]` places gems of the
/// library (`Edit::add_gem`): a cut by its key (`round`, `core::kCuts`; all
/// twelve can be made), a size in millimetres (`6.5`, or `7x5` for a cut
/// that does not take one diameter, `core::takes_one_diameter`, which takes
/// one number as its length and the width from its standard ratio;
/// `core::parse_gem_size`), and a
/// material by its key (`ruby`, `core::kGemMaterials`; diamond if none),
/// all checked first. It then waits for points on surfaces, and places one
/// gem at each: its table along the surface's outward normal, its girdle
/// `depth` below the surface (0 if none; a negative depth raises it), and
/// its girdle turned `angle` degrees about the normal (0 if none) from
/// world +X, or +Y where the normal is nearly along X. Each gem goes on the
/// Gems layer (`StandardLayer::Gems`), made in the same undo step if the document
/// has none, named by its cut, size and material (`gem_object_name`), as
/// an undo step of its own, and the log gives its carat estimate.
///
/// The wait for points on surfaces asks "Point on surface" until Enter on
/// an empty line or Esc. A click answers it on the faces of an object of a
/// visible, unlocked layer, gems left out, that the click's ray meets
/// first (a locked object's faces hide what is behind them): the display
/// mesh finds the object (`core::pick_mesh_hit`), and the kernel the exact
/// point and normal (`geometry::surface_frame`), once, as the click lands.
/// A point typed instead is taken with world +Z as its normal. While the
/// cursor is over a face, the view marks the point and draws the mesh's
/// normal there as a short line; the first click of a double-click is not
/// taken back in this wait: two quick clicks are two answers.
///
/// `cutter` adds, for each selected gem, its cutting solid made to the
/// standard spec (`geometry::make_cutter`, `core::CutterSpec::standard`):
/// a plain solid named "Cutter — <the gem's name>", on the Cutters layer
/// (`StandardLayer::Cutters`), made in the same step if the document has none, all
/// of them one undo step. It refuses a selection that holds anything but
/// gems, naming the first such object, and adds nothing if any cutter
/// cannot be made. A cutter keeps no link to its gem (ADR013): `difference`
/// then cuts the seats, the metal its target and the cutters its tools.
///
/// `head [<prongs>] [<wire>]` adds, for each selected gem, a prong head
/// (`geometry::make_head`): the gem's standard prongs
/// (`core::ProngSpec::standard`), their count and wire diameter as typed
/// if given (the tips and the feet following the wire), and the standard
/// gallery for them (`core::standard_gallery`).
/// Each is a plain solid named "Head — <the gem's name>", on the Settings
/// layer (`StandardLayer::Settings`), made in the same step if the document has
/// none, all of them one undo step, with no link to its gem (ADR025): a
/// union with the shank makes it metal. It refuses a selection that holds
/// anything but gems, naming the first such object, a count or a wire
/// outside `core::ProngSpec`'s ranges, and a count below what a selected
/// gem's cut takes (`core::least_prongs`, naming it), before anything is
/// made; it adds nothing if any head cannot be made.
///
/// `gems along <cut> <size> <gap> [<material>] [<depth>]` sets a row of
/// gems along a curve on an object, picked in that order: the object
/// first, then the curve. The cut, size and material are taken as `gem`
/// takes them; the gap, 0 or more, is between neighbouring girdles. One
/// job samples the curve (`geometry::sample_curve`), spaces the stones'
/// centres along it, their lengths along it (`core::space_along`: from
/// the start of an open curve, as many as fit; round a closed one, the
/// most that fit, the gaps evened out), and sets a gem at each on the
/// object's surface nearest it (`geometry::surface_frame`): its table
/// along the surface's outward normal there, or, on a surface that is no
/// solid's, the normal on the side the whole curve lies on; its girdle
/// `depth` below the surface (0 if none); its length along the curve.
/// Set on the surface and sunk, stones can come nearer than they were
/// spaced on the curve: the row is then spaced wider (round a loop, a
/// stone fewer at least) until neighbouring girdles keep the gap
/// (`core::girdle_gap`, within 5 µm). Stones that are no neighbours, on a
/// curve that doubles back, are not checked. The gems go on the Gems
/// layer, made in the same step if the document has none, named as `gem`
/// names them, all of them one undo step; the log gives how many, and how
/// near the nearest two neighbours' girdles come. Refused before the job
/// starts: an object picked first that is a curve or a gem, a second that
/// is not a curve, a negative gap; refused by the job, adding nothing: a
/// curve too short for one stone, a place where no gem can sit, or a gap
/// the row cannot keep.
///
/// `halo <size> [<gap>]` sets a halo about the one selected gem: round
/// brilliants `size` mm across, of the centre's material, round its
/// girdle (`core::halo_stations`), their girdles `gap` mm from the
/// centre's and from each other's (`core::HaloSpec::kStandardGap` if none
/// is typed), in the centre's girdle plane, the gaps evened out; and the
/// halo's frame (`geometry::make_halo_frame`): a prong shared by each two
/// neighbours, the halo stones' standard prong wire and tip
/// (`core::ProngSpec::standard`), and a rail below the stones through
/// them. One job makes them all: the stones on the Gems layer, named as
/// `gem` names them, and the frame a plain solid named
/// "Halo — <the centre's name>" on the Settings layer, each layer made in
/// the same step if the document has none, all of it one undo step. The
/// centre keeps no link to either (ADR025). Refused before the job starts:
/// a selection of anything but one gem, a size or a gap outside
/// `core::HaloSpec`'s ranges (logged under the word), a centre round which
/// no ring of 3 such stones fits, and stones that come further apart than
/// their prongs can hold (`core::SettingError::GapTooWide`).
///
/// `pave <cut> <size> <gap> [<material>]` packs stones over a region of a
/// solid, picked in that order: the solid first, then a flat closed curve
/// that outlines the region. The cut, size and material are taken as `gem`
/// takes them; the gap, 0 to 2 mm, is between neighbouring girdles, and
/// the margin the outermost keep from the curve is the gap too
/// (`core::PaveSpec::standard`: the stone's width across, its crown's
/// height as the depth its girdle is sunk, so the table is flush, and the
/// beads between them). One job lays the stones out on a hexagonal lattice
/// in the curve's plane (`geometry::plane_outline`, `core::pave_points`)
/// and casts each place along the plane's normal, from beyond the solid
/// on the curve's side, onto the solid's display mesh
/// (`core::pick_mesh_hit`), the kernel giving the exact point and normal
/// (`geometry::surface_frame`); a place that misses the solid is dropped.
/// Set on a curved surface and sunk, stones come nearer than they were
/// laid out: the lattice is then laid out wider by what the nearest fell
/// short, up to 8 times, the first layout in which every girdle keeps the
/// gap (within 5 µm) taken, else the one that keeps the most stones once
/// those too near a stone kept before them are dropped
/// (`core::drop_crowded`). A bead (`geometry::make_bead`) is raised at the
/// middle of each three neighbouring stones and on the open side of each
/// pair at the edge (`core::bead_points`), cast as the stones are; the
/// stones' seats are cut (`geometry::make_cutter`, the standard spec) and
/// the beads united with what is left. The result replaces the solid, its
/// name, layer and role kept, and the stones go on the Gems layer, named
/// as `gem` names them, the layer made in the same step if the document
/// has none, all of it one undo step; the log gives how many stones were
/// set, how many laid out were dropped, and how near the nearest two
/// girdles come. Refused before the job starts: a first object that is a
/// gem or no solid, a second that is no flat closed curve, a gap or a
/// stone outside `core::PaveSpec`'s ranges; refused by the job, changing
/// nothing: a region where no stone fits or that lies over no part of the
/// solid, and a bead that would stand apart from it.
///
/// The ring commands make rings as a jeweller draws them, the finger along
/// world Y through the origin (`geometry/ring.hpp`). A size is a scale and
/// a value, two words (`us 7`, `uk N1/2`, `iso 54`, `jp 14`;
/// `core::parse_ring_size`); a profile is a kind (`half-round`, `comfort`,
/// `flat`, `flat-comfort`, `knife-edge`, `court`; `core::ProfileKind`), a
/// width and a thickness. Each adds one object to the current layer:
/// - `ring rail <scale> <size>`: the circle of the ring's inside, in the
///   XZ plane, starting at its bottom (`geometry::make_ring_rail`);
/// - `ring profile <kind> <width> <thickness>`: the profile, a closed
///   curve standing at the origin in the YZ plane, across the finger
///   along Y and its thickness down along −Z: moved down by the rail's
///   radius, it stands on the rail's start, ready for `sweep one`;
/// - `ring shank <scale> <size> <kind> <width> <thickness> [<top width>]
///   [<top thickness>]`: the solid shank (`geometry::make_shank`), the
///   profile at the bottom and one of the same kind at the top, its width
///   and thickness the bottom's unless given: a solid of revolution, or a
///   sweep that tapers from one to the other.
/// A word or a size refused is logged under it, and adds nothing.
///
/// `union`, `difference`, `intersection`, `fillet`, `chamfer` and `metal`
/// refuse a selection that holds a gem, naming it, before they compute
/// anything: a gem keeps the shape of its cut and is never metal (ADR022).
///
/// `union`, `difference`, `intersection`, `cutter`, `cut gems`, `head`,
/// `gems along`, `halo` and `pave` run as jobs, on the
/// document's worker (`DocumentController::jobs`, ADR024): their checks
/// run first, here, then the job starts on isolated copies of the inputs
/// and the log says so; the edit is pushed, as one undo step, when the
/// job lands, and a failure or a cancel is logged then. While a job runs,
/// every command that may change the document (`Changes::Document` in
/// `kCommands`) is refused before it runs or asks for anything, with
/// "Busy: <job> — Esc cancels"; the others run. A job command takes no
/// clicked point, so a double-click never takes one back.
///
/// `move <vector>`, `rotate <angle> [<axis point>] [<axis direction>]` and
/// `scale <factor>` place the selected objects, in place and as one undo
/// step (`placement_edit`), as a gumball drag does: angles in degrees
/// (`deg` allowed), turning counter-clockwise about the axis, and a factor
/// above 0. `rotate` turns about the selection's bounds centre, square to
/// the plane of the view the cursor was last over (the Top view's until
/// then), unless told otherwise; `scale` scales about that centre.
///
/// `render [<word>...]` asks for a picture of the design (`render_requested`)
/// as the studio is set (`kept_studio_settings`), but for what its words say,
/// in any order and for this picture alone: a size (`1600x1200`), a quality
/// (`draft`), a light (`dark-studio`), `floor` or `transparent`, `polished` or
/// `satin`, a view (`top`), the alloy for plain solids (`18k-white`, or
/// `auto`), and the `.png` file to write it to (`take_word`). A word that says
/// none of these, or says again what another did, is refused with a caret
/// under it. It asks for nothing more and shows no dialog, so that it can be
/// run with nobody there.
///
/// `batch [<word>...]` and `turntable [<word>...]` ask in the same way for
/// many pictures (`batch_requested`), as the dock keeps them
/// (`kept_batch_settings`) but for their words. Those are the ones of
/// `render` without the file, and besides: the folder the pictures go to,
/// known by a slash in it (`"C:/pictures"`, `./pictures`), and `replace`, to
/// write over the files that are there. `batch` takes any number of views and
/// of alloys, `auto` being the design's own: those typed are the ones
/// rendered, and none of those kept. `turntable` takes how many pictures go
/// round (`36`).
///
/// A command typed without all its arguments asks for the rest, one at a
/// time, by name ("Centre point:", "Radius:"), in the log and as the
/// line's placeholder; the arguments typed are checked first. The answer
/// is typed, one argument of its kind, its error marked at its column; or,
/// for a point that is a place (not a direction or a vector, typed), it
/// is a click in a view: snapped to the geometry of a shown object within
/// `kSnapRadius` pixels of the cursor (`core::find_snap`), of the kinds
/// `set_snap_kinds` turned on; or else on the construction plane of that
/// view (`core::plane_for`), rounded to the grid step while Grid Snap is
/// on (`set_grid_snap`) and then kept square to the plane's axes from the
/// command's last point while Ortho is on (`set_ortho`). While a point is
/// asked for, the view under the cursor marks where a click would put it,
/// with the kind's name when it snaps to an object, else "Grid", "Ortho"
/// or both when they apply. A command whose last argument repeats (a polyline's
/// points) asks for more until Enter on an empty line, once it has as many as
/// the command takes at the least (two), and draws the run so far as the views' overlay; Enter on
/// an empty line otherwise takes a default where the command has one (none has, yet), and else asks
/// again. Esc cancels, and so does any change to the document or the selection; nothing is pushed
/// until every argument is in. The first click of a double-click is taken back: if it ran the
/// command, its edit is undone and the point asked for again. The fillet's wait for edges is the
/// same state: one prompt at a time, and the same rules for clicks, Enter and Esc.
class CommandPanel final : public QWidget {
    Q_OBJECT

public:
    /// `document` and `viewports` must outlive the panel.
    CommandPanel(DocumentController& document, ViewportGrid& viewports);

    /// Runs `line` as if it had been typed and entered: echoed in the log,
    /// parsed, then run or, short of its arguments, asked for. A command
    /// that waits ends first, as Esc ends it, and settles. The line is not
    /// added to the typed history, which Up recalls, and what is being typed
    /// stays. What a ribbon button does.
    void run(const QString& line);

    /// What Esc does when nothing is typed, in this order: cancels the
    /// command that waits, if one does (a wait for points on surfaces keeps
    /// what it placed); else cancels the job that runs, if one does. Returns
    /// whether it did either; if not, Esc is Edit > Select None.
    bool escape();

    /// The full names of the commands, in the order they were registered.
    [[nodiscard]] std::vector<QString> command_names() const;

    /// What the command named `name`, in full, takes, in order; empty for
    /// one that takes nothing, or that no command is named.
    [[nodiscard]] std::span<const core::ArgumentSpec> arguments_of(std::string_view name) const;

    /// Logs `text` as a line of its own, as a command's outcome is logged:
    /// what the main window has to say that should outlast the status bar,
    /// such as every note of an import.
    void note(const QString& text);

    /// Whether a command waits: for picks in the views, or for an argument.
    [[nodiscard]] bool waiting() const noexcept { return prompt_.has_value(); }

    /// Hands a click in a view to the command that waits, if one does:
    /// returns whether it took the click.
    bool take_click(const PickRequest& request);

    /// The last click was the first of a double-click: takes back what it
    /// did. Returns whether the panel took that click, and so this.
    bool withdraw_click();

    /// The edges picked so far, in the order they were first picked.
    [[nodiscard]] std::span<const geometry::EdgeId> picked_edges() const noexcept;

    /// The snap kinds a click may snap to. Each of the aids' setters marks
    /// and reports (`pointed`) again where the cursor last was over a view.
    void set_snap_kinds(core::SnapKindSet kinds);
    [[nodiscard]] core::SnapKindSet snap_kinds() const noexcept { return snap_kinds_; }

    /// The step a point clicked on a construction plane rounds to, or none
    /// to leave it where the ray meets the plane ("Grid Snap").
    void set_grid_snap(std::optional<core::GridStep> step);
    [[nodiscard]] std::optional<core::GridStep> grid_snap() const noexcept { return grid_step_; }

    /// Whether a point clicked on a construction plane is kept square to
    /// the plane's axes from the waiting command's last point ("Ortho").
    void set_ortho(bool on);
    [[nodiscard]] bool ortho() const noexcept { return ortho_; }

Q_SIGNALS:
    /// A command began or stopped waiting (`waiting`).
    void waiting_changed();

    /// A command is about to run or to ask for its arguments, however it
    /// was entered: `name` is its full name ("sweep one").
    void command_started(const QString& name);

    /// What came of the last command: `text`, the last line it logged, and
    /// whether it was `done`: for one that may change the document
    /// (`Changes::Document`), whether it changed it; for any other, whether
    /// nothing it was given was refused. Sent once for each line run, when it
    /// is over: as it returns, or, for one that waits, when the wait ends (a
    /// cancel is not done), or, for one that starts a job, when the job lands
    /// or fails, the document no longer busy. A command run while that job
    /// goes on settles before it, the document busy still.
    void settled(const QString& text, bool done);

    /// The command that waits for points on surfaces was given one, clicked
    /// or typed: `text`, the last line it logged, says what came of it, and
    /// `placed` how many it has placed so far, one more only if it took this.
    void surface_answered(const QString& text, std::size_t placed);

    /// `render` was run: a picture is wanted, made as `settings` says, and
    /// written to `file` if that is not empty.
    void render_requested(const lilivy::ui::StudioSettings& settings, const QString& file);

    /// `batch` or `turntable` was run: the pictures of `order` are wanted,
    /// each made as `settings` says but for what the batch does.
    void batch_requested(const lilivy::ui::StudioSettings& settings,
                         const lilivy::ui::BatchOrder& order);

    /// The cursor moved over a view, or left them: `point` is where a click
    /// there would put a point (`clicked_point`, with ortho only while a
    /// click would answer the command), none if nowhere or off the views.
    /// Computed once per move, for the marker and for anyone showing it.
    void pointed(const std::optional<lilivy::core::Point3>& point);

protected:
    /// Takes Up, Down and Tab from the input line, and leaves the undo and
    /// redo keys to the Edit menu, and Del on an empty line, with no command
    /// waiting, to Edit > Delete.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    using Handler = void (CommandPanel::*)(const core::ParsedCommand&);

    /// What a command that waits for edges does with them.
    enum class EdgeOperation : std::uint8_t { Fillet, Chamfer };

    /// A command waiting for edges of one solid: `size` is the radius or
    /// the distance.
    struct EdgePrompt {
        EdgeOperation operation;
        core::Millimetres size;
        geometry::ObjectId object;
        std::vector<geometry::EdgeId> picked;
        /// `picked` before the last click, which a double-click puts back.
        std::vector<geometry::EdgeId> before_click;
    };

    /// A command waiting for its arguments: `command` holds those given so
    /// far, `arguments` what the command takes.
    struct ArgumentPrompt {
        core::ParsedCommand command;
        std::vector<core::ArgumentSpec> arguments;
        /// How many arguments there were before the last click gave one,
        /// which a double-click puts back.
        std::optional<std::size_t> before_click;
    };

    /// What a command that waits for points on surfaces does with each:
    /// returns whether it changed the document.
    using SurfaceHandler = bool (CommandPanel::*)(const core::ParsedCommand&,
                                                  const geometry::SurfacePoint&);

    /// A command waiting for points on surfaces: `command`, checked, is
    /// handed with each point to `handler`.
    struct SurfacePrompt {
        core::ParsedCommand command;
        SurfaceHandler handler;
        /// How many points changed the document so far.
        std::size_t placed;
        /// The normal under the cursor, drawn as a short line, if any.
        std::optional<core::Polyline> normal_line;
    };

    using Prompt = std::variant<EdgePrompt, ArgumentPrompt, SurfacePrompt>;

    /// The cut, size and material a `gem` command names.
    struct GemChoice {
        core::Cut cut;
        core::GemSize size;
        core::GemMaterial material;
    };

    /// What `gems along` was asked for, all of it read on the UI thread:
    /// the stones and their gap and depth, the layer they go on (and
    /// whether to make it), their name, and the names of the object and
    /// the curve for the log.
    struct AlongOrder {
        GemChoice choice;
        core::Millimetres gap;
        core::Millimetres depth;
        core::LayerId layer;
        bool add_layer;
        std::string name;
        std::string target_name;
        std::string curve_name;
    };

    /// What `halo` was asked for, all of it read and laid out on the UI
    /// thread: the centre and its name, the halo's and its prongs' numbers,
    /// the stones, their name and the frame's, the two layers (and whether to
    /// make each), and the names of the solids near the stones, the job's
    /// inputs.
    struct HaloOrder {
        core::Gem centre;
        core::HaloSpec halo;
        core::ProngSpec prongs;
        std::vector<core::Gem> stones;
        std::string stone_name;
        std::string frame_name;
        core::LayerId gems_layer;
        core::LayerId settings_layer;
        bool add_gems;
        bool add_settings;
        std::string centre_name;
        std::vector<std::string> near_names;
    };

    /// The edit a `halo` job makes on the worker from `order`: the layers
    /// it lacks, the frame (`geometry::make_halo_frame`, the first stage of
    /// the progress) and the stones, meshed (the second), one group. A stage
    /// is left for each solid near the stones (`halo_line`).
    [[nodiscard]] static std::expected<geometry::Edit, geometry::GeometryError> halo_edit(
        const HaloOrder& order, const geometry::Interrupt& interrupt);

    /// The line the log gives for the halo of `order`, which names those of
    /// `near`, the solids near its stones, that the stones run into: a head
    /// made on the same centre has its prongs where they go (#137). Told and
    /// not refused, for the head may be the one to go; a solid the kernel
    /// cannot tell of is named as such. Refused only if it is stopped.
    [[nodiscard]] static std::expected<QString, geometry::GeometryError> halo_line(
        const HaloOrder& order, std::span<const JobInput> near,
        const geometry::Interrupt& interrupt);

    /// The solids of the document whose boxes meet that of `stones`.
    [[nodiscard]] std::vector<geometry::ObjectId> solids_near(
        std::span<const core::Gem> stones) const;

    /// A command a click ran: the prompt before that click, and whether
    /// the command changed the document (with one edit, to undo).
    struct RunByClick {
        ArgumentPrompt prompt;
        bool changed_document;
    };

    /// A point a click gives, and what it snapped to, if anything: an
    /// object, or else the grid, ortho or both.
    struct ClickedPoint {
        core::Point3 point{};
        std::optional<core::SnapKind> snap;
        bool on_grid = false;
        bool ortho = false;
    };

    void add_command(const std::string& name, std::vector<core::ArgumentSpec> arguments,
                     Handler handler);

    void entered();
    /// Echoes `line`, parses it and runs or asks: the end of `entered` and
    /// all of `run`. `remember` adds it to the typed history.
    void submit(const QString& line, bool remember);
    void recall(bool older);
    /// Completes the typed command name; false if nothing could follow it.
    bool complete();

    void run_box(const core::ParsedCommand& command);
    void run_undo(const core::ParsedCommand& command);
    void run_redo(const core::ParsedCommand& command);
    void run_layer_new(const core::ParsedCommand& command);
    void run_layer_current(const core::ParsedCommand& command);
    void run_zoom_extents(const core::ParsedCommand& command);
    /// `view four`, `view perspective`, `view top`, `view front`, `view right`.
    void run_view(const core::ParsedCommand& command);
    void run_delete(const core::ParsedCommand& command);
    void run_select_all(const core::ParsedCommand& command);
    void run_select_none(const core::ParsedCommand& command);
    void run_line(const core::ParsedCommand& command);
    void run_polyline(const core::ParsedCommand& command);
    void run_circle(const core::ParsedCommand& command);
    void run_arc(const core::ParsedCommand& command);
    void run_curve(const core::ParsedCommand& command);
    void run_rectangle(const core::ParsedCommand& command);
    void run_sphere(const core::ParsedCommand& command);
    void run_cylinder(const core::ParsedCommand& command);
    void run_cone(const core::ParsedCommand& command);
    void run_torus(const core::ParsedCommand& command);
    void run_extrude(const core::ParsedCommand& command);
    void run_revolve(const core::ParsedCommand& command);
    void run_sweep_one(const core::ParsedCommand& command);
    void run_sweep_two(const core::ParsedCommand& command);
    void run_loft(const core::ParsedCommand& command);
    void run_union(const core::ParsedCommand& command);
    void run_difference(const core::ParsedCommand& command);
    void run_intersection(const core::ParsedCommand& command);
    void run_fillet(const core::ParsedCommand& command);
    void run_chamfer(const core::ParsedCommand& command);
    void run_metal(const core::ParsedCommand& command);
    void run_gem(const core::ParsedCommand& command);
    void run_cutter(const core::ParsedCommand& command);
    void run_cut_gems(const core::ParsedCommand& command);
    void run_head(const core::ParsedCommand& command);
    void run_gems_along(const core::ParsedCommand& command);
    void run_halo(const core::ParsedCommand& command);
    /// `pave`, in `command_pave.cpp`: its checks here, its job there.
    void run_pave(const core::ParsedCommand& command);
    /// The halo `command` asks for: its stone and gap (the standard gap if
    /// none is typed), at the centre's girdle plane; or nothing, the word
    /// out of `core::HaloSpec`'s range logged under it.
    [[nodiscard]] std::optional<core::HaloSpec> halo_spec(const core::ParsedCommand& command);
    /// The row `order` asks for, made on the worker from `inputs`, the
    /// object and the curve, isolated: the curve sampled, the gems spaced
    /// and set (`spaced_row`), then each meshed and added, the nearest
    /// girdles measured for the log.
    [[nodiscard]] static std::expected<LoggedEdit, geometry::GeometryError> gems_along(
        std::span<const JobInput> inputs, const geometry::Interrupt& interrupt,
        const AlongOrder& order);
    /// The gems of `order` along `curve`, set on `surface`, their girdles
    /// no nearer than the gap (within `kGapSlack`): spaced on the curve
    /// (`core::space_along`) and set (`row_along`), then spaced wider by
    /// what the nearest neighbours fell short (round a loop, at least to a
    /// stone fewer), up to `kSpacingTries` times.
    /// Refused if none fits, or if the gap cannot be kept.
    [[nodiscard]] static std::expected<std::vector<core::Gem>, geometry::GeometryError> spaced_row(
        const geometry::SampledCurve& curve, const geometry::Shape& surface,
        const AlongOrder& order, const geometry::Interrupt& interrupt);
    /// The gems of `order` at `stations`, each on `surface` nearest its
    /// station (`geometry::surface_frame`), its length along the curve: on
    /// the outward normal of a solid, else on the normals all turned to the
    /// side the curve lies on (`core::row_normals`), whose points' middle is
    /// `middle`.
    [[nodiscard]] static std::expected<std::vector<core::Gem>, geometry::GeometryError> row_along(
        const geometry::Shape& surface, std::span<const core::Station> stations,
        const core::Point3& middle, const AlongOrder& order, const geometry::Interrupt& interrupt);
    void run_ring_rail(const core::ParsedCommand& command);
    void run_ring_profile(const core::ParsedCommand& command);
    void run_ring_shank(const core::ParsedCommand& command);
    /// The ring size the scale at `index` and the value after it name; or,
    /// logged under the word at fault, why not.
    [[nodiscard]] std::optional<core::RingSize> ring_size_at(const core::ParsedCommand& command,
                                                             std::size_t index);
    /// The kind of profile the word at `index` names; or, logged under it,
    /// why not.
    [[nodiscard]] std::optional<core::ProfileKind> profile_kind_at(
        const core::ParsedCommand& command, std::size_t index);
    /// The outline of a `kind` profile `width` wide and `thickness` thick,
    /// typed at `width_column` and `thickness_column`; or, logged under the
    /// one at fault, why not.
    [[nodiscard]] std::optional<core::ProfileOutline> profile_of(core::ProfileKind kind,
                                                                 core::Millimetres width,
                                                                 std::size_t width_column,
                                                                 core::Millimetres thickness,
                                                                 std::size_t thickness_column);
    /// The cut, size and material `command` names, the cut and the size its
    /// first two words and the material, if given, the word at
    /// `material_at`, checked as a gem of them can be made; or, logged
    /// under the word at fault, why not.
    [[nodiscard]] std::optional<GemChoice> gem_choice(const core::ParsedCommand& command,
                                                      std::size_t material_at = 2);
    /// Places one gem of `command` at `at`: what the `gem` command's wait
    /// for points on surfaces does with each.
    bool place_gem(const core::ParsedCommand& command, const geometry::SurfacePoint& at);
    /// `render`, in `command_render.cpp`.
    void run_render(const core::ParsedCommand& command);
    void run_batch(const core::ParsedCommand& command);
    void run_turntable(const core::ParsedCommand& command);
    void ask_for_batch(const core::ParsedCommand& command, BatchKind kind);
    void run_move(const core::ParsedCommand& command);
    void run_rotate(const core::ParsedCommand& command);
    void run_scale(const core::ParsedCommand& command);

    /// The centre of the selected objects' bounds, if anything is selected.
    [[nodiscard]] std::optional<core::Point3> selection_centre() const;
    /// Places the selected objects by `placement`, as one undo step
    /// (`placement_edit`), and logs `done`; or logs why not.
    void place(const std::expected<core::Transform, core::TransformError>& placement,
               const QString& done);

    /// Starts waiting for edges of the one selected solid, the size (the
    /// command's first argument) checked first, or logs what is wrong.
    void start_edge_prompt(EdgeOperation operation, const core::ParsedCommand& command);
    /// Runs the operation on the picked edges and ends the wait; if the
    /// geometry refuses them, logs why and keeps waiting.
    void finish_edge_prompt();
    /// Starts waiting for points on surfaces, each handed with `command`
    /// to `handler`.
    void start_surface_prompt(const core::ParsedCommand& command, SurfaceHandler handler);
    /// A click while a command waits for points on surfaces: the face under
    /// it found on the display mesh, its exact point and normal from the
    /// kernel, handed to the command; or logged, why not.
    void take_surface_click(const PickRequest& request);
    /// Hands `at` to the command that waits for points on surfaces, which
    /// goes on waiting: its edit does not cancel it (`answering_`).
    void answer_surface(const geometry::SurfacePoint& at);
    /// Says what came of the point just given (`surface_answered`).
    void say_surface_answer();
    /// Ends the wait for points on surfaces, keeping what it placed, and
    /// logs how many.
    void finish_surface_prompt();
    /// Ends the wait, changing nothing, and logs `why`.
    void cancel_prompt(const QString& why);
    /// Ends the command that waits, if one does, as Esc does: a wait for
    /// points on surfaces is finished, any other cancelled. Returns whether
    /// one waited.
    bool end_wait();
    /// Ends the wait: no command waits, nothing is drawn picked, and no
    /// view marks a point.
    void end_prompt();
    /// Draws what the command that waits has picked over the scene: the
    /// edges picked, or the run of points given so far.
    void show_overlay();

    [[nodiscard]] EdgePrompt* edge_prompt() noexcept;
    [[nodiscard]] SurfacePrompt* surface_prompt() noexcept;
    [[nodiscard]] ArgumentPrompt* argument_prompt() noexcept;
    [[nodiscard]] const ArgumentPrompt* argument_prompt() const noexcept;

    /// Runs `command` if it has every argument it takes, or starts asking
    /// for the rest.
    void run_or_ask(core::ParsedCommand command);
    /// Runs `command`, which has every argument it takes, and says what came
    /// of it (`settled`), unless it waits or a job goes on with it.
    void execute(const core::ParsedCommand& command);
    /// Forgets what the last command logged and did: another begins.
    void begin_outcome();
    /// Says what came of the command that is over (`settled`).
    void settle(bool done);
    /// Asks for the next argument, or runs the command if it has them all
    /// and its last does not repeat.
    void ask_next();
    /// Ends the wait and runs the command with the arguments given.
    void run_prompted();
    /// Takes `line`, typed while an argument is asked for, as its answer.
    void answer(const QString& line);
    /// The argument asked for next, if any: the next one the command
    /// takes, or one more of a repeating last.
    [[nodiscard]] std::optional<core::ArgumentSpec> next_argument() const;
    /// Where a click described by `request` puts a point, the aids taken
    /// in this order:
    ///
    /// 1. an object snap (`snap_at`, the kinds `set_snap_kinds` turned on)
    ///    wins outright, and nothing below applies to it;
    /// 2. else the point where the ray meets the view's construction plane
    ///    (`core::plane_for`);
    /// 3. rounded to the grid step (`core::snap_to_grid`), if Grid Snap is
    ///    on;
    /// 4. then kept square to the plane's axes from the waiting command's
    ///    last point (`core::ortho`, `ortho_base`), if Ortho is on and
    ///    there is such a point.
    ///
    /// None if the ray meets neither an object to snap to nor the plane.
    [[nodiscard]] std::optional<ClickedPoint> clicked_point(const PickRequest& request) const;
    /// The last point the waiting command was given that is a place (not a
    /// direction or a vector), typed or clicked: where ortho keeps a click
    /// square from. None with no command waiting for arguments, or while
    /// the argument it asks for next is not one a click answers.
    [[nodiscard]] std::optional<core::Point3> ortho_base() const;
    /// What `clicked` snapped to, for a person: the object snap's kind,
    /// else "Grid", "Ortho" or both, else nothing.
    [[nodiscard]] static QString describe(const ClickedPoint& clicked);
    /// Reports where a click would put a point (`pointed`), and marks it
    /// while one is asked for.
    void hover(const PickRequest& request);
    /// `hover` while a command waits for points on surfaces: marks the
    /// face point under the cursor and draws its normal.
    void hover_surface(const PickRequest& request);
    /// `hover` again where the cursor last was, if over a view.
    void hover_again();

    /// The selected object `id`, which the model holds: the selection holds
    /// only objects of the model.
    [[nodiscard]] const geometry::Object& selected_object(geometry::ObjectId id) const;

    /// Whether the selection holds a gem, which a command that would change a
    /// shape or a role leaves alone (ADR022); if so, logs the first by name.
    [[nodiscard]] bool refuses_a_gem();

    /// The shapes of the selected objects, in pick order, if from `least`
    /// to `most` are selected; else logs `wanted` with the count selected,
    /// and returns none.
    [[nodiscard]] std::optional<std::vector<geometry::Shape>> selected_shapes(
        std::size_t least, std::size_t most, const QString& wanted);

    /// Adds `shape`, named `name`, to the current layer and logs `done`; or
    /// logs why the shape, or its addition, was refused.
    void add_shape(const QString& name,
                   const std::expected<geometry::Shape, geometry::GeometryError>& shape,
                   const QString& done);

    /// Adds every one of `shapes`, each named `name`, to the current layer
    /// as one undo step, and logs `done`; or, if any was refused, adds none
    /// and logs why.
    void add_shapes(const QString& name,
                    std::span<const std::expected<geometry::Shape, geometry::GeometryError>> shapes,
                    const QString& done);

    /// Whether from `least` to `most` objects are selected; if not, logs
    /// `wanted` with the count selected.
    [[nodiscard]] bool selection_counts(std::size_t least, std::size_t most, const QString& wanted);

    /// What a boolean computes on the worker from its inputs, in pick order.
    using ShapeJob =
        std::move_only_function<std::expected<geometry::Shape, geometry::GeometryError>(
            std::span<const JobInput>, const geometry::Interrupt&)>;

    /// What a job command makes on the worker: the one edit its landing
    /// pushes.
    using EditJob = std::move_only_function<std::expected<geometry::Edit, geometry::GeometryError>(
        std::span<const JobInput>, const geometry::Interrupt&)>;

    /// Starts `job` on the worker under `title`, on the objects `inputs`, in
    /// that order: each isolated (`geometry::isolated`), its mesh copied,
    /// here on the UI thread. Logs that it started, or why it did not.
    void run_job(QString title, std::span<const geometry::ObjectId> inputs, Job job);

    /// `run_job` for a command whose job makes one edit: the landing pushes
    /// it and logs `done`, or the reason it was refused. A landing after the
    /// panel is gone pushes nothing.
    void run_edit_job(QString title, std::span<const geometry::ObjectId> inputs, EditJob make,
                      QString done);

    /// The same for a job that makes its line for the log too.
    using LoggedJob = std::move_only_function<std::expected<LoggedEdit, geometry::GeometryError>(
        std::span<const JobInput>, const geometry::Interrupt&)>;
    void run_logged_job(QString title, std::span<const geometry::ObjectId> inputs, LoggedJob make);

    /// What the body a boolean makes is called, where it goes and what it
    /// is made of.
    struct ResultBody {
        std::string name;
        core::LayerId layer;
        core::BodyRole role;
    };

    /// The body a difference makes: the target's, the first picked, name,
    /// layer and role. None, and the gem named in the log, if it is a gem.
    [[nodiscard]] std::optional<ResultBody> target_result();

    /// The body a union or an intersection makes, whatever the pick order:
    /// the name and layer of the first metal object picked, else of the
    /// first picked, and the role `core::united_role` gives. None, and both
    /// alloys named in the log, if two are of different alloys.
    [[nodiscard]] std::optional<ResultBody> united_result();

    /// Replaces the selected objects with the shape `make` computes from
    /// them on the worker, as one undo step: each of them removed, and the
    /// shape added, meshed on the worker, as `result`. Logs `done` when it
    /// lands, or why not.
    void replace_selection_job(QString title, ResultBody result, ShapeJob make, QString done);

    /// Cuts the seats of `gems` in `target`, as one job and one undo step:
    /// a cutter for each (`geometry::make_cutter`, the standard spec), all
    /// taken from the target in one difference, which replaces the target
    /// with its name, layer and role. The gems stay; the cutters are not
    /// kept. The log tells of metal left too thin to make. Refused, the
    /// object named in the log, if the target is a gem or not a solid, or
    /// any of `gems` is not a gem. Both are objects of the selection.
    void seat_job(geometry::ObjectId target, std::span<const geometry::ObjectId> gems);

    /// Pushes `edit`, then logs `done` or the reason it was refused;
    /// returns whether it was pushed.
    bool push(geometry::Edit edit, const QString& done);

    void report(const QString& text);
    /// Logs `message` under a caret at `column` of the line just echoed.
    void report_error(std::size_t column, const QString& message);

    DocumentController* document_;  // Not owned; outlive the panel.
    ViewportGrid* viewports_;
    core::CommandRegistry registry_;
    std::vector<Handler> handlers_;  // By handler id.
    // Children of the panel, which owns them.
    QLineEdit* input_;
    QPlainTextEdit* log_;
    std::vector<QString> history_;  // Lines entered, oldest first.
    std::size_t recalled_ = 0;      // The history entry shown; its size if none.
    QString draft_;                 // The line being typed, kept while recalling.
    QString rejection_;             // The last reason the document gave.
    std::optional<Prompt> prompt_;  // The command that waits, if one does.
    /// What a double-click takes back if the last click the panel took gave
    /// a command its last argument, and so ran it.
    std::optional<RunByClick> ran_by_click_;
    core::SnapKindSet snap_kinds_ = core::SnapKindSet::all();
    std::optional<core::GridStep> grid_step_;
    bool ortho_ = false;
    /// Whether the command that waits for points on surfaces is pushing
    /// its edit, which then cancels nothing.
    bool answering_ = false;
    // What the command that runs has come to, for `settled`.
    QString last_report_;   // The last line it logged.
    bool changed_ = false;  // Whether the document has changed.
    bool refused_ = false;  // Whether something it was given was refused.
    /// Whether the job that runs is a command's: it settles when it ends.
    bool own_job_ = false;
    /// Where the cursor last was over a view, until it left them.
    std::optional<PickRequest> last_hover_;
    /// The view the cursor was last over, or last clicked in: whose plane
    /// `rotate` turns in by default.
    core::StandardView last_view_ = core::StandardView::Top;
};

}  // namespace lilivy::ui
