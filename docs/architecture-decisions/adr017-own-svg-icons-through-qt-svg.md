# ADR017: Icons are our own SVG set, rendered and tinted through Qt Svg

- Status: Accepted
- Date: 2026-12-08

## Context

The shell needs icons: on the Layers panel, on the docks' title bars, and,
once the ribbon and Quick Commands arrive, one per command. They must follow
the shell's colours: drawn in the interface's tones, dimmed when disabled,
accented when checked. Three things were open:

- **Whose drawings.** Qt ships no icon set. Free sets exist under licences
  of their own; the CAD programs that jewellers know have icons that are
  theirs, and a set drawn after them would be derived from them.
- **What renders an SVG.** Qt reads SVG only through the Qt Svg module,
  which vcpkg packages as `qtsvg`, a port separate from `qtbase`.
  `QIcon(":/x.svg")` goes through Qt Svg's icon-engine plugin: a static Qt
  (vcpkg's `x64-linux`) must import the plugin at link time and a shared Qt
  (`x64-windows`) must find it at run time, the class of failure
  `cmake/QtRuntime.cmake` exists for; and the plugin draws a file in the
  colours written in it, so it cannot tint.
- **How an icon is tinted.** A `QIconEngine` subclass could tint as it
  paints, but `QIcon` takes it as an owning raw pointer, outside the safe
  subset (ADR008).

## Decision

We will draw our own icons, as original work under the repository's licence
(GPL-3.0-or-later), not derived from any icon set or product. Each is an SVG
on a 24-unit grid, outlined, with one `stroke-width` on its root group and
two colours only: ink (authored `#262D1C`) for what is given and accent
(authored `#7D914D`) for what a command makes or acts on. They live in
`src/ui/icons/` and are compiled in as Qt resources under
`:/lilivy/icons/`.

We will add `qtsvg` from vcpkg, without its default features (ADR011), and
render the icons ourselves: `ui::IconSet` reads a file, replaces the two
authored colours with theme tokens for each state (normal, selected,
checked, disabled) and the stroke width for each size, and renders it with
`QSvgRenderer` into pixmaps at 16, 20 and 32 pixels (title bars, panels,
the ribbon) for each device pixel ratio in use, added to a `QIcon` with
`addPixmap`. Rejected: the icon-engine
plugin (a plugin to deploy, and no tint), a `QIconEngine` subclass (an
owning raw pointer), PNGs drawn per size (one master per icon serves every
size and every theme), and a third-party set (a licence to track, and a
style that is not ours).

*Amended 2026-12-25 by [ADR029](adr029-five-themes-switched-live.md):* the
icons are now rendered and tinted by a `QIconEngine` of our own as they are
painted, so that they follow a change of theme.

## Consequences

- One more vcpkg port, built once per triplet and cached; on Windows,
  `Qt6Svg.dll` is copied beside each executable by vcpkg as the other Qt
  libraries are. The first CI run after the change rebuilds it.
- An icon is data and a theme is a row of tints: a light theme, if one is
  ever added, needs no new drawings.
- A colour replacement that finds nothing would be silent, so a test checks
  every file: its view box, its single stroke width, no colour but the
  two, no text or raster, and that the disabled rendering differs from the
  normal one.
- Icons are judged by eye: a milestone that adds icons ends with the owner
  looking at the running application, since no gate can say an icon reads.
