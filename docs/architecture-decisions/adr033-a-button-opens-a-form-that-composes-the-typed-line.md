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
- A command run while the job of a form goes on settles before it, and
  `settled` does not say which command it speaks of. The forms so far start no
  job; the first that does has to tell the two apart.
