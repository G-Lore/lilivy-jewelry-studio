# ADR031: Translations are Qt Linguist's `.ts` files, read by our own translator; numbers and typed commands stay the same in every language

- Status: Accepted
- Date: 2026-12-26

## Context

The interface was in English alone, and it is to be in Spanish, both
Portugueses and French as well. Every text already went through Qt's `tr`.
What was open was the way from a translator's work to the screen, and what
else changes with the language.

Qt's own way is `lupdate`, which collects the texts from the source into a
`.ts` file (XML), Linguist, which edits it, and `lrelease`, which compiles it
into a `.qm` file that `QTranslator` reads. vcpkg's `qttools` brings
`lrelease` and builds Linguist, Assistant and Designer with it, for a
conversion of a few hundred texts. Ubuntu's `qt6-l10n-tools` package has both
tools, and Windows has no such package.

The other ways were:

- **A committed `.qm`**, compiled by hand. It is a binary nobody can review,
  and one more thing to forget after each change.
- **gettext**, with `.po` files. More translators know it, but it means a
  second set of tools beside the `tr` that is in the code already.
- **A table of our own** in C++ or JSON. No editor for translators opens it,
  and nothing keeps it in step with the source.

## Decision

We will keep translations as `.ts` files in `src/ui/translations/`, build
them into the program as they are, and read them with a `QTranslator` of our
own, `TsTranslator`.

**The file that is reviewed is the file that runs.** Qt's documentation
describes the format, `lupdate` keeps it and Linguist edits it, and reading
it takes a `QXmlStreamReader` and a hash table. No tool for translations is
needed to build the program, on any platform.

**A message is found by its context, its English text and its comment, all
exact.** One that is missing or unfinished shows in English.

**A language is two files.** `lilivy_<key>.ts` has our texts, and `lupdate`
keeps it. `qt_<key>.ts` has the few texts of Qt and KDDockWidgets that reach
our users, such as the buttons of a dialog, and is written by hand: Qt's own
catalogues come compiled, and hold thousands of texts that we never show.

**A count is two texts**, "1 object" and "%1 objects", and never Qt's
plural forms (`%n`): each language has its own number of those, and English
would need a translation file too.

**The language is chosen as the program starts**, from the setting
`ui/language`, or from the system's languages when there is none
(`language_for`). Portuguese with no region is Brazil's. Changing it asks for
a restart. Changing it live was rejected: every widget would have to know how
to set all its texts again, and none of the tests that build one window would
notice a widget that forgot. The restart is the window's ordinary close, with
its questions, and then a new process with the design's file as its argument,
which the command line takes from now on.

**Numbers are written the same in every language**, with a decimal point and
no grouping: `install_language` makes the C locale the default. A measure
read from the screen can then be typed in the command line, where a comma
parts the coordinates of a point. Until now numbers followed the system.

**What is typed is never translated:** the names of commands, of their
arguments and of their options. A tutorial, a script or a colleague's
instruction then works in every language. A prompt calls an argument by a
translated name, from a table in `command_prompts.cpp`.

**What is saved in a design is not translated again.** The names of new
objects are made in the language in use, and from then on they are the
design's. The layers Lilivy makes by itself are the one exception to leaving
names alone: `known_layer` finds the layer of the gems under its name in any
language, so that a design begun in English and carried on in Spanish does
not end up with both a "Gems" and a "Gemas". The names come from the
translation files, and a mark in the design's file was rejected: designs
saved before would not have it, nor would a file from another program.

## Consequences

- A restart runs the program from where its own file is. A package that takes
  that file away as the program ends, as an AppImage does, will need the
  package's path there. Where the file is gone, a message box says that
  Lilivy has to be opened by hand.
- The texts are parsed at every start, some hundreds of them.
- `lupdate` finds only a `tr` that it can tell the class of. A free function
  translates through a class with `Q_DECLARE_TR_FUNCTIONS`, or marks its text
  with `QT_TRANSLATE_NOOP`.
- A text built from pieces cannot be translated. Sentences are written whole,
  with `%1` where a value goes.
- `core`, `geometry` and `render` have no Qt, so the errors they word are in
  English for now. *Amended 2026-12-27:* they are translated too, below.
- A layer that a person names "Gems" is taken for the gems' layer, as it
  already was, and now so is one named "Gemas", whatever the language.
- A translation of one of those four names, once released, is not changed:
  designs made with it would no longer be found.
- An upgrade of Qt or KDDockWidgets may reword a text of theirs, which then
  shows in English until `qt_<key>.ts` follows.

## Amendment, 2026-12-27: the errors of the layers with no Qt

An error of `core`, `geometry` or `render` carries a `core::Message`: its
English text with places for values, and the values, each a text, a number or
another message. `ui::translated` looks the text up, then puts the values in
it, so a sentence may place them in another order, and "the radius" is
translated inside the sentence that names it. `core::marked` and
`core::phrase` mark a text for `lupdate`, as `tr` does, and refuse one with
the wrong number of places when it is compiled.

The ways rejected were a code for each error with its words in `ui`, which
would part each of some 300 texts from the line that knows why it is said, and
a translator handed down to the layers, which would make each error's text in
the language of the moment, leaving no English to test or to report.

What is wrong inside a file that is read stays in English, as a value of a
translated sentence: it serves whoever mends the file. The words of the
kernel, of openNURBS, of Blender and of the system stay as they give them.

A name used as a value, "the radius", brings its article and its gender into
a sentence that does not know them. A translation is worded so that nothing
agrees with it or joins it ("%3: %1 %2 no tiene área").
