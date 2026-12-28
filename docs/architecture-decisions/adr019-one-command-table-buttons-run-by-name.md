# ADR019: One command table drives the ribbon and Quick Commands, and a button runs a command by name through the command line

- Status: Accepted, amended by [ADR033](adr033-a-button-opens-a-form-that-composes-the-typed-line.md): a button whose command takes values opens a form
- Date: 2026-12-08

## Context

Every modeling command so far is typed: `CommandPanel` registers each one
with the command-line parser (`core::CommandRegistry`), asks for missing
arguments one at a time, takes clicks in the views as points, and logs
every result and error under the line. The shell now gets buttons for the
same commands, in two places: a ribbon of tabs at the top, and a Quick
Commands dock at the left. Each button needs an icon, a label, a tooltip,
an enabled state and a place; a later rung adds Gems, and with it a tab,
rows and icons.

Two questions decide most of the code:

- **Where the list of buttons lives.** Each widget could list its own
  buttons, or one table could describe every command once.
- **What a button does.** It could call the command's handler, or a
  controller method, directly; or it could hand the command line its name,
  as if the user had typed it.

## Decision

We will describe every command once, in one `constexpr` table
(`ui::kCommands`, `ui/command_catalogue.hpp`): its registry name, label,
one-sentence tooltip, ribbon tab and group, whether it is on Quick
Commands, and what it needs before it is enabled (`Needs`). The table has
one row per command the command line registers and no other, which a test
checks both ways. A tab exists if and only if a row names it, in enum
order. The icon (`<name with hyphens>.svg`) and the action's object name
(`cmd_<name with underscores>`) are derived from the name.

`ui::CommandActions` makes one `QAction` per row. The ribbon's pages, the
Quick Commands buttons (`setDefaultAction`) and Edit > Delete all show
those actions, so a command has one enabled state and one tooltip
wherever it appears.

A triggered action runs its command **by name through the command line**,
`CommandPanel::run(name)`: echoed in the log, parsed, then run or asked
for, exactly as typed, except that it does not enter the typed history
that Up recalls, and it cancels a command that waits first, as Esc would.
After it, the main window opens the Command dock if it was closed and
focuses its line, where the prompt and any error are. The parser stays in
`core`; the table, the actions and the widgets are `ui`.

*Amended 2026-12-28 by [ADR033](adr033-a-button-opens-a-form-that-composes-the-typed-line.md):*
a button whose command takes values opens a form, which runs the line it
composes through the same `CommandPanel::run`.

The Edit menu's Undo, Redo, Select All and Select None stay silent calls
on the controller: those keys are pressed constantly, and must not write
a line in the log each time. Their buttons narrate. That is the one
deliberate duplicate.

Rejected:

- **A list per widget.** The ribbon and Quick Commands would drift apart,
  and a new command or tab would mean editing every widget and every test.
- **Buttons that call handlers directly.** Each would need its own way to
  ask for arguments, take clicks and report errors, or would skip them;
  one path through the command line keeps prompts, picks and errors where
  they already are and already tested, and every button teaches the typed
  command (the tooltip shows its name).

## Consequences

- A new command is a registry entry, a table row and, if it has a button,
  an icon; the ribbon and Quick Commands follow with no other change, and
  the tests that count the buttons and name the tabs are updated with it.
  A new tab is an enum value (and its place in `kRibbonTabs`), a title, a
  settings key, and its rows.
- A button runs nothing the command line could not: a command that a
  button needs must first exist as a typed one.
- Each click on a button writes its echo in the log, as typing would.
- The table holds the translatable labels and tooltips (marked with
  `QT_TRANSLATE_NOOP` in the context `lilivy::ui::CommandActions`), so a
  translation covers the ribbon, Quick Commands and Edit > Delete at once.
