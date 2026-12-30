// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>
#include <QtGlobal>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lilivy::ui {

/// A tab of the ribbon, in the order the ribbon shows them. A tab is shown
/// if and only if a row of `kCommands` names it (`ribbon_tabs`).
enum class RibbonTab : std::uint8_t {
    Curve,
    Surface,
    Solid,
    Transform,
    Gems,
    Rings,
    Settings,
    Render,
    View
};

/// Every tab there can be, in enum order.
inline constexpr std::array kRibbonTabs{RibbonTab::Curve,     RibbonTab::Surface, RibbonTab::Solid,
                                        RibbonTab::Transform, RibbonTab::Gems,    RibbonTab::Rings,
                                        RibbonTab::Settings,  RibbonTab::Render,  RibbonTab::View};

/// What a command's button needs before it is enabled: nothing, something
/// selected, something to undo or something to redo. One that opens a form
/// needs nothing: the form says what to select.
enum class Needs : std::uint8_t { Nothing, Selection, Undo, Redo };

/// Whether running a command may change the document (`Document`: an edit,
/// an undo, a layer) or only what is shown and selected (`Nothing`). While
/// the document is busy with a job, a `Document` command is refused before
/// it runs or asks for anything (`CommandPanel::run`).
enum class Changes : std::uint8_t { Document, Nothing };

/// One command as the buttons show it. `name` is the command line's own
/// name for it (`CommandPanel::command_names`); `label` and `tooltip` are
/// marked for translation in the context `lilivy::ui::CommandActions`.
/// `group` parts the buttons of a tab: a divider stands wherever it changes.
/// A row with neither a tab nor a place on the Quick Commands dock has no
/// button and no icon.
struct CommandDescriptor {
    std::string_view name;
    const char* label;
    const char* tooltip;
    std::optional<RibbonTab> tab;
    std::uint8_t group;
    bool quick;
    Changes changes;
    Needs needs;
};

/// Every command, in display order: one row per command the command line
/// registers, and no other. The ribbon, the Quick Commands dock and the
/// actions behind both are made from it, and nothing else names a command.
inline constexpr std::array kCommands{
    CommandDescriptor{
        .name = "undo",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Undo"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Take back the last change"),
        .tab = std::nullopt,
        .group = 0,
        .quick = true,
        .changes = Changes::Document,
        .needs = Needs::Undo},
    CommandDescriptor{.name = "redo",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Redo"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Put back the change last undone"),
                      .tab = std::nullopt,
                      .group = 0,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Redo},
    CommandDescriptor{.name = "select all",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Select All"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Select every object that can be picked"),
                      .tab = std::nullopt,
                      .group = 0,
                      .quick = true,
                      .changes = Changes::Nothing,
                      .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "select none",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Select None"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Clear the selection"),
        .tab = std::nullopt,
        .group = 0,
        .quick = true,
        .changes = Changes::Nothing,
        .needs = Needs::Selection},
    CommandDescriptor{
        .name = "delete",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Delete"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Delete the selected objects"),
        .tab = std::nullopt,
        .group = 0,
        .quick = true,
        .changes = Changes::Document,
        .needs = Needs::Selection},
    CommandDescriptor{
        .name = "line",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Line"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "A line between two points"),
        .tab = RibbonTab::Curve,
        .group = 1,
        .quick = true,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "polyline",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Polyline"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                     "Straight segments through points; Enter ends it"),
        .tab = RibbonTab::Curve,
        .group = 1,
        .quick = true,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{.name = "rectangle",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Rectangle"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "A rectangle from two opposite corners"),
                      .tab = RibbonTab::Curve,
                      .group = 1,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Nothing},
    CommandDescriptor{.name = "circle",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Circle"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "A circle from its centre and radius"),
                      .tab = RibbonTab::Curve,
                      .group = 2,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "arc",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Arc"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "An arc through three points"),
        .tab = RibbonTab::Curve,
        .group = 2,
        .quick = true,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{.name = "curve",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Curve"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "A smooth curve through points; Enter ends it"),
                      .tab = RibbonTab::Curve,
                      .group = 3,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Nothing},
    CommandDescriptor{.name = "extrude",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Extrude"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Sweep the selected curves along a vector"),
                      .tab = RibbonTab::Surface,
                      .group = 1,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Selection},
    CommandDescriptor{.name = "revolve",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Revolve"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Turn the selected curves about an axis"),
                      .tab = RibbonTab::Surface,
                      .group = 1,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Selection},
    CommandDescriptor{
        .name = "sweep one",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Sweep 1 Rail"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                     "Sweep profiles along one rail; pick the rail first"),
        .tab = RibbonTab::Surface,
        .group = 2,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Selection},
    CommandDescriptor{.name = "sweep two",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Sweep 2 Rails"),
                      .tooltip = QT_TRANSLATE_NOOP(
                          "lilivy::ui::CommandActions",
                          "Sweep one closed profile between two rails; pick the rails first"),
                      .tab = RibbonTab::Surface,
                      .group = 2,
                      .quick = false,
                      .changes = Changes::Document,
                      .needs = Needs::Selection},
    CommandDescriptor{.name = "loft",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Loft"),
                      .tooltip = QT_TRANSLATE_NOOP(
                          "lilivy::ui::CommandActions",
                          "A surface or a solid through the selected sections, in pick order"),
                      .tab = RibbonTab::Surface,
                      .group = 2,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Selection},
    CommandDescriptor{
        .name = "box",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Box"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "A box from its three sizes"),
        .tab = RibbonTab::Solid,
        .group = 1,
        .quick = true,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{.name = "sphere",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Sphere"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "A sphere from its centre and radius"),
                      .tab = RibbonTab::Solid,
                      .group = 1,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "cylinder",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Cylinder"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                     "A cylinder from its base, axis, radius and height"),
        .tab = RibbonTab::Solid,
        .group = 1,
        .quick = true,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{.name = "cone",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Cone"),
                      .tooltip = QT_TRANSLATE_NOOP(
                          "lilivy::ui::CommandActions",
                          "A cone, or a cone cut short, from its base, axis, radii and height"),
                      .tab = RibbonTab::Solid,
                      .group = 1,
                      .quick = false,
                      .changes = Changes::Document,
                      .needs = Needs::Nothing},
    CommandDescriptor{.name = "torus",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Torus"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "A torus from its centre, axis and two radii"),
                      .tab = RibbonTab::Solid,
                      .group = 1,
                      .quick = false,
                      .changes = Changes::Document,
                      .needs = Needs::Nothing},
    CommandDescriptor{.name = "union",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Union"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Join the selected solids into one"),
                      .tab = RibbonTab::Solid,
                      .group = 2,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Selection},
    CommandDescriptor{
        .name = "difference",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Difference"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                     "Cut the solids picked after the first out of the first"),
        .tab = RibbonTab::Solid,
        .group = 2,
        .quick = true,
        .changes = Changes::Document,
        .needs = Needs::Selection},
    CommandDescriptor{.name = "intersection",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Intersection"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Keep what the two selected solids share"),
                      .tab = RibbonTab::Solid,
                      .group = 2,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Selection},
    CommandDescriptor{
        .name = "fillet",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Fillet"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                     "Round edges of the selected solid; pick them, then Enter"),
        .tab = RibbonTab::Solid,
        .group = 3,
        .quick = true,
        .changes = Changes::Document,
        .needs = Needs::Selection},
    CommandDescriptor{
        .name = "chamfer",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Chamfer"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                     "Bevel edges of the selected solid; pick them, then Enter"),
        .tab = RibbonTab::Solid,
        .group = 3,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Selection},
    // On Solid, not Gems: an alloy is what a solid is cast in, and a gem can
    // never be made metal.
    CommandDescriptor{
        .name = "metal",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Metal"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                     "Cast the selection in the alloy typed (18k-yellow), or none"),
        .tab = RibbonTab::Solid,
        .group = 4,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Selection},
    CommandDescriptor{.name = "move",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Move"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Move the selection by a vector"),
                      .tab = RibbonTab::Transform,
                      .group = 1,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Selection},
    CommandDescriptor{.name = "rotate",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Rotate"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Turn the selection about an axis, in degrees"),
                      .tab = RibbonTab::Transform,
                      .group = 1,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Selection},
    CommandDescriptor{.name = "scale",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Scale"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Scale the selection about its centre"),
                      .tab = RibbonTab::Transform,
                      .group = 1,
                      .quick = true,
                      .changes = Changes::Document,
                      .needs = Needs::Selection},
    CommandDescriptor{
        .name = "gem",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Gem"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "Gems of the cut and size typed (round 1.5), set on the surfaces clicked"),
        .tab = RibbonTab::Gems,
        .group = 1,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "gems along",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Gems Along"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "A row of gems of the cut, size and gap typed (round 1.5 0.2) along the curve "
            "selected second, on the object selected first"),
        .tab = RibbonTab::Gems,
        .group = 1,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Selection},
    CommandDescriptor{
        .name = "cutter",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Cutter"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "A cutting solid for each selected gem, for a difference to cut its seat"),
        .tab = RibbonTab::Gems,
        .group = 2,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "cut gems",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Cut Gems"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "Cut the seats of the selected gems in the metal selected first, in one step"),
        .tab = RibbonTab::Gems,
        .group = 2,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "ring shank",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Shank"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "A ring shank of the size and profile typed (us 7 comfort 3 1.8), tapered if the "
            "top differs"),
        .tab = RibbonTab::Rings,
        .group = 1,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "ring rail",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Ring Rail"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "The circle inside a ring of the size typed (us 7, uk N1/2, iso 54, jp 14)"),
        .tab = RibbonTab::Rings,
        .group = 2,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{.name = "ring profile",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Ring Profile"),
                      .tooltip = QT_TRANSLATE_NOOP(
                          "lilivy::ui::CommandActions",
                          "A shank's cross-section of the kind and size typed (comfort 3 1.8)"),
                      .tab = RibbonTab::Rings,
                      .group = 2,
                      .quick = false,
                      .changes = Changes::Document,
                      .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "head",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Head"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "A prong head for each selected gem, its prongs and wire as typed (head 6 0.8) or "
            "the stone's standard"),
        .tab = RibbonTab::Settings,
        .group = 1,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "halo",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Halo"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "A ring of round stones of the size typed about the selected gem, with prongs "
            "shared between them and a rail below (halo 0.8 0.15)"),
        .tab = RibbonTab::Settings,
        .group = 1,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "pave",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Pavé"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "Stones of the cut and size typed packed over the region a flat closed curve "
            "outlines on the selected object, their seats cut and beads raised between them "
            "(pave round 1.0 0.15)"),
        .tab = RibbonTab::Settings,
        .group = 1,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Selection},
    CommandDescriptor{
        .name = "render",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Render"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "A picture of the design made by Blender, as the Render dock is set or as typed "
            "(render draft top 1600x1200)"),
        .tab = RibbonTab::Render,
        .group = 1,
        .quick = false,
        .changes = Changes::Nothing,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "batch",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Batch"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "Pictures of several views in several metals, written to a folder, as the Render "
            "dock is set or as typed (batch top front 18k-white \"C:/pictures\")"),
        .tab = RibbonTab::Render,
        .group = 2,
        .quick = false,
        .changes = Changes::Nothing,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "turntable",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Turntable"),
        .tooltip = QT_TRANSLATE_NOOP(
            "lilivy::ui::CommandActions",
            "Numbered pictures all the way round the design, written to a folder, as the Render "
            "dock is set or as typed (turntable 36 draft \"C:/pictures\")"),
        .tab = RibbonTab::Render,
        .group = 2,
        .quick = false,
        .changes = Changes::Nothing,
        .needs = Needs::Nothing},
    CommandDescriptor{.name = "zoom extents",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Zoom Extents"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Fit every view to the whole model"),
                      .tab = RibbonTab::View,
                      .group = 1,
                      .quick = true,
                      .changes = Changes::Nothing,
                      .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "view four",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Four Views"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Show the four views"),
        .tab = RibbonTab::View,
        .group = 2,
        .quick = false,
        .changes = Changes::Nothing,
        .needs = Needs::Nothing},
    CommandDescriptor{.name = "view perspective",
                      .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Perspective"),
                      .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                                   "Fill the view area with Perspective"),
                      .tab = RibbonTab::View,
                      .group = 2,
                      .quick = false,
                      .changes = Changes::Nothing,
                      .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "view top",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Top"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Fill the view area with Top"),
        .tab = RibbonTab::View,
        .group = 2,
        .quick = false,
        .changes = Changes::Nothing,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "view front",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Front"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Fill the view area with Front"),
        .tab = RibbonTab::View,
        .group = 2,
        .quick = false,
        .changes = Changes::Nothing,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "view right",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Right"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Fill the view area with Right"),
        .tab = RibbonTab::View,
        .group = 2,
        .quick = false,
        .changes = Changes::Nothing,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "layer new",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "New Layer"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Add a layer of the name typed"),
        .tab = std::nullopt,
        .group = 0,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
    CommandDescriptor{
        .name = "layer current",
        .label = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions", "Current Layer"),
        .tooltip = QT_TRANSLATE_NOOP("lilivy::ui::CommandActions",
                                     "Make the layer of the name typed the current one"),
        .tab = std::nullopt,
        .group = 0,
        .quick = false,
        .changes = Changes::Document,
        .needs = Needs::Nothing},
};

/// Whether the command named `name` may change the document: true for a
/// name no row has, so that a command left out of the catalogue is refused
/// while busy rather than let through.
[[nodiscard]] constexpr bool changes_document(std::string_view name) noexcept {
    return std::ranges::none_of(kCommands, [name](const CommandDescriptor& command) {
        return command.name == name && command.changes == Changes::Nothing;
    });
}

/// Whether `command` has a button, on the ribbon or on Quick Commands, and
/// so an icon.
[[nodiscard]] constexpr bool has_button(const CommandDescriptor& command) noexcept {
    return command.tab.has_value() || command.quick;
}

/// The name of `command`'s icon: its name with spaces as hyphens
/// (`sweep-one`), drawn in `src/ui/icons/<icon>.svg`.
[[nodiscard]] std::string icon_name(std::string_view command);

/// The object name of `command`'s action: `cmd_` and its name with spaces
/// as underscores (`cmd_sweep_one`).
[[nodiscard]] QString action_name(std::string_view command);

/// The tabs the ribbon shows: those a row of `kCommands` names, in enum
/// order.
[[nodiscard]] std::vector<RibbonTab> ribbon_tabs();

/// The tab's title, translated.
[[nodiscard]] QString tab_title(RibbonTab tab);

/// The tab's name in settings and object names, in lower case (`solid`),
/// untranslated.
[[nodiscard]] std::string_view tab_key(RibbonTab tab) noexcept;

}  // namespace lilivy::ui
