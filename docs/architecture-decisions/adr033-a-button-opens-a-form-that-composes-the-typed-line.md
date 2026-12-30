# ADR033: A button whose command takes values opens a form, which composes the line a person would type

- Status: Accepted
- Date: 2026-12-28

## Context

Every command is a button (ADR019), and a button runs its command by name
through the command line, as typed. For a command that takes nothing, such as
`union`, that is all there is to it. One that takes values asks for them there,
one at a time: **Shank** starts five questions, "Scale:", "Size:", "Kind:",
"Width:", "Thickness:", each answered with a word or a number typed without a
mistake.

So the button saves typing two words, and the rest is still the command line.
A person has to know that a scale is `us`, `uk`, `iso` or `jp`, that a profile
is `half-round` or `knife-edge`, in English whatever the program's language,
and cannot see the five values together or change one before the ring is made.
The arguments that may be left out are never asked for, so a button cannot
make a tapered shank at all. The owner, trying the program, found the buttons
to be shortcuts to commands and not tools.

What a command does with its values, how it refuses them and how it is undone
are right as they are, and are tested through the line.

## Decision

We will give a command that takes values a **form**, which its button opens in
the place of the question in the command line. The form **composes the line a
person would type and hands it to `CommandPanel::run`**. It calls no handler
and makes no edit.

- **A form is a description**, `ui::CommandForm` (`command_form.hpp`): one
  `FormField` for each argument of the command, under the argument's own name,
  in order. A test holds the two together. Its ranges and its lists come from
  `core` (`kProfileWidths`, `kProfileKinds`, `ring_sizes`), which is what
  refuses a value, so a form can neither offer what is refused nor lack what is
  new. `form_of` says whether a command has one; `kCommands` stays the table of
  the commands, and says nothing of forms.
- **One panel shows any form**, `ui::ToolPanel`: a list for a choice, in the
  user's language, and a number field for a length. It is a page of the
  Properties dock, in the place of the properties while it is open. Another
  dock would take room from the views, and a dialog would cover them.
- **The command says what came of it**, `CommandPanel::settled`: the last line
  it logged and whether it did what it was asked, sent when it is over, which
  for a job is when the job lands. Done, the form closes and keeps its values
  for the next time; refused, it stays with the reason under it.
- **Esc** ends the command that waits, then the job, then the form, then the
  selection, one at each press.
- **What a command needs selected is a row of its form too** (added
  2026-12-30), `ui::FormSlot`: `cut gems` asks for the metal and the gems,
  and its row names what was picked or says to click it. The slots are read
  from the selection, which stays the one input of every command: while the
  form is open the selection is what fills them, in the order the command
  takes, whatever the order picked. So a form may be of slots alone, and no
  button of one is dead with nothing selected.
- **While a form with slots is open, a click in a view is the form's**
  (`ToolPanel::take_pick`). A plain click adds, where it would have replaced
  the selection: to pick a metal and then a curve, a person clicks one and
  then the other, and never needs Shift. An object of the wrong kind is
  refused in the panel rather than taken and refused by the command; one more
  for a slot that is full takes the place of the one there; a click on
  nothing lets nothing go. Ctrl+click removes as ever. The gumball, whose
  handles would take some of those clicks, stands aside while any form is
  open.
- **A command that starts a job keeps its form until the job lands**: the
  fields closed, and Stop in the place of Create. One that waits for points
  on surfaces, `gem`, keeps it until Done, and says how many it has placed.

This amends what ADR019 says a button does: a button whose command has no form
runs it by name as before. The rest of that record stands, and so does its
reason: there is one path to an edit, the log shows the line that made it, and
using the buttons teaches the commands. Typed, a command still asks for its
arguments one at a time.

Rejected:

- **A form that calls the command's handler, or makes the edit.** A second way
  in would have its own checks and its own errors, and would skip the log.
- **A dialog for each command**, written by hand. Each would copy its ranges
  and its wording, and be laid out and translated by itself.
- **Making the form from the command's registration alone.** The registry
  knows that `kind` is a word, not which words there are, what a person calls
  them or what range a width has.
- **A plain click that adds only while a slot is empty, and replaces the
  selection once all are full.** The same click would do two things, by what
  the panel holds and not by what the person did, and the second would empty
  every slot to change one.
- **Slots that hold their own objects, apart from the selection.** The views,
  the undo and the locked layers would each have to know of a second set of
  picked objects, and the line composed would not be one a person could type.
- **Errors under the field at fault.** `settled` carries the text and not the
  argument. The sentence names what is wrong, and a form is a few rows long.

## Consequences

- A command that takes values needs its form: a list of fields and their
  titles, translated. The test of the fields fails when an argument is added to
  the command and not to the form.
- A form says a little less than the line: a ring's size is one its scale is
  marked in, while the line also takes `us 7.1`.
- A refusal is found when Create is pressed, not as a value is changed: a band
  more than twice as thick as it is wide is refused by the command, and the
  form does not know the rule.
- `settled` does not say which command it speaks of. A form tells its own by
  when it comes: a line settles as it is run, or when its wait ends, before
  any other can, or when its job lands, and anything run beside the job
  settles while the document is still busy.
- With a form that has slots open, nothing else can be selected with the
  mouse: a person who meant to select closes the form first (Esc). What was
  selected and suits no slot is let go as the form opens.
