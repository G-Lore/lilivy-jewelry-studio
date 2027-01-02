# ADR029: Five themes, one token table each, switched live; the icons and the docks' borders are drawn by us

- Status: Accepted
- Date: 2026-12-25
- Issue: #63

## Context

ADR018 themed the shell from one table of colour tokens and shipped one
theme, dark. Before a first release the owner wants a choice of themes, as
code editors give, a light one and a mid-grey one like an illustration
program's among them, changed without a restart. Three things stood in the
way:

- **Icons were rendered once**, tinted for the only theme, into the pixmaps
  of a `QIcon` (ADR017). A button keeps the icon it was given, so a change of
  theme would have to find every button and give it another.
- **KDDockWidgets draws what no palette reaches** (#63): the line around a
  dock in a grey written in its code, and a dock's body in the style's
  lightened Button colour.
- **Layer colours belong to the design.** They are kept in its file, and a
  curve is drawn in its layer's colour straight on the view's background.

## Decision

We will ship five themes: Green (ADR018's, unchanged, and the first start's),
Dark, Light, Gray and Blue. Each is a whole table of the same tokens
(`src/ui/src/theme_colours.hpp`), checked at compile time to list every token
in order. `ui::set_theme` changes the palette, the style sheet and the colour
scheme together; the choice is made in View > Theme and kept as `ui/theme`.
No theme follows the system's light or dark setting.

**Colours are read when something is painted**, never kept: changing the
palette repaints every widget, the viewports included, and each reads the
tokens again. The theme in use is mutable global state, which the coding
standard (§4, rule 5) forbids elsewhere: it is as global as the palette Qt
keeps for the application, only `set_theme` writes it, and only the GUI
thread reads it.

**Icons tint themselves.** `IconSet` hands out a `QIcon` over our own
`QIconEngine`, which renders the SVG for the theme, size, pixel ratio and
state it is painted in, and keeps each rendering. ADR017 rejected an engine
because `QIcon` takes it by raw pointer; since then the coding standard (§1,
rule 5) says how an object is handed to a library that documents taking it
over, `std::make_unique<T>(…).release()` in the call itself, and the engine
is handed over that way.

**The docks are drawn by us.** Our KDDockWidgets view factory, which already
gave the title bars their icons, now also makes the library's `Group`,
`Stack` and `FloatingWindow` as subclasses that replace only `paintEvent`.
This is the library's public way to customise its views; nothing is patched.

**New layers keep their colours in every theme.** No colour reads at 3:1 on
all five view backgrounds: on Light it needs a relative luminance of at most
0.19, on Gray at least 0.42 or almost none, and on the dark ones at least
0.18. A colour chosen by the theme of
the moment would be as unreadable in the next one, and would make a design's
file depend on how the window looked. The colours also stand for materials.

Rejected: handing every button a new icon on a change (each new widget would
have to remember to), a style sheet for the docks (it cannot reach a line
that `paintEvent` draws), patching KDDockWidgets, and user-defined themes
(contrast could not be checked).

## Consequences

- A test holds every theme to WCAG 2: text at 4.5:1 on the surfaces it is
  set on, outlines and the views' marks, the gumball's handles included, at
  3:1.
- A new token needs a value in five tables, or the code does not compile.
- Code that stores a colour or a tinted pixmap, instead of reading it as it
  paints, will show the old theme after a change.
- In Light, the Default layer's gold is 1.48:1 on the view and the gems'
  near-white 1.15:1; in Gray, ruby, sapphire and amethyst are under 1.3:1.
  Solids are told apart by their shading and dark edges. A curve under 2:1 is
  drawn in its layer's colour with an outline a pixel wide around it
  (`view.outline`), so no design is recoloured to suit the window. The
  outline is for the curves that are lost, not for all those under 3:1:
  ruby on the dark themes is at 2.5:1, and stays as it is.
- A KDDockWidgets upgrade that changes how those three views paint must be
  read against `dock_views.cpp`.
