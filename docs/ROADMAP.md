# Roadmap

## The strategy in one paragraph

A jewelry CAD for its owner's own design work, free and open source, built
on OpenCASCADE with a Qt interface (ADR007). The bet that orders everything
below: **the generic CAD plumbing comes before the jewelry tools** — a
viewport, selection, snaps, a gumball, undo and file I/O are what every
jewelry tool stands on, and building a halo generator before them would
mean building it twice. Rendering comes after both, because a design that
cannot yet be modeled has nothing to render; and an assistant that works in
a design comes last, once what it would drive is fit to release.

## Ship order

| # | Deliverable | Shape | State | Detail |
|---|---|---|---|---|
| 1 | Lilivy Jewelry Studio | desktop app (Linux first, Windows) | in build | [PROGRESS.md](PROGRESS.md) |

## The ladder

- **M0 — Toolchain and workflow.** Build, CI gates under Valgrind and
  sanitizers, the contribution workflow. Depends on nothing.
- **M1 — Application shell.** A Qt window with dockable panels
  (KDDockWidgets), four viewports showing an OpenCASCADE shape, layers,
  undo/redo, a command line. Depends on M0, and on OpenCASCADE and Qt being
  installable on the reference platform and in CI.
- **M2 — Modeling core.** Curves, sweeps and rail sweeps, booleans, fillets,
  the gumball and object snaps; STEP and STL import/export. Depends on M1.
- **M3 — Jewelry tools.** Gem library, gems placed on surfaces, cutters,
  heads and prongs, halos, pavé, ring rails and profiles; STL ready for
  printing. Depends on M2.
- **M4 — Interchange.** Rhino `.3dm` through openNURBS; mesh repair with
  Manifold. Depends on M2.
- **M5 — Render studio.** Metal and gem materials, Blender's Cycles
  (5.3 or newer, run as a separate program: ADR028) with dispersion, batch
  renders. Depends on M3.
- **M6 — First release.** The open
  [bugs](https://github.com/G-Lore/lilivy-jewelry-studio/labels/bug), the
  release build among them (#147); the checks still to be made by hand
  (#58, #100, #103, #167, #203, #206, #211, #214); packages for Windows and
  Linux. Depends on M4 and M5.
- **M7 — An assistant's way in.** An MCP server through which an AI
  assistant reads an open design, runs commands on it and checks the result
  (#174); its reach and its safety are for an ADR to settle first. Depends
  on M6.
- **M8 — A piece from a description.** A written description becomes an
  ordinary design, made with the same commands a person uses (#175).
  Depends on M7.

## Current position

As of [PROGRESS's snapshot](PROGRESS.md), the only dated status: M0, M1,
M2, M3, M4 and M5 have landed. Next is M6, a first release.

Six pull requests after M5, on no rung of the ladder, made the interface
ready to be shown. It has five colour themes, changed at once from the View
menu (ADR029); the main window draws its own frame, with the menus and the
title in one bar, on Windows and Linux (ADR030); and its texts, error
messages among them, are in English, Spanish, French and the Portuguese of
Brazil and of Portugal, while typed commands stay the same in all (ADR031).
Tests check that each translation is whole and fits a window 1280 pixels
wide as it first opens. What they cannot see is left for the first release:
the frame on real desktops (#203, #206), native readers (#211), and the
owner's look at the themes and at the latest Spanish (#214).

M5, the render studio, makes pictures of a design with Blender's Cycles,
which the user installs and Lilivy runs as a
separate program (ADR028). Every gem material has its dispersion and its
colour by depth, every alloy its colour, each with its source or marked as
the project's choice ([rendering.md](rendering.md)). The `render` command
and the Render dock show the picture as it forms while the design can go on
being edited, and save it as PNG, or its scene as `.blend`. `batch` and
`turntable` write many pictures to a folder with nobody there: views by
metals, or all the way round the design. The owner looked at the pictures
of a whole ring and accepted them.

M4, interchange, brought openNURBS in through a vcpkg port of our own
(ADR026) and, on it, a reader and a writer of Rhino `.3dm` files. Imported
meshes, STL's and Rhino's, are now welded, checked and united where they
overlap with Manifold, and built into solids without sewing where they
close (ADR027). Every import, and the `.3dm` export, runs on the worker
thread with Cancel, and Export for Printing can
unite overlapping parts instead of refusing them, when asked. So a design
can start from a Rhino file and go back to one. The tests check both
directions through openNURBS; a check by hand, with real files and in
Rhino itself, is still to be done (#167).

M3 ran as two tracks of pull requests. The first,
gems and rings, built a native `.lilivy` file and the File menu to keep a
design in it, metal alloys with their casting weight, the twelve library
cuts as gem solids set on clicked surfaces, a cutter for each, ring sizes
in four scales with shank profiles and shanks, and STL ready for
printing. The second, settings, first moved long geometry to one worker
thread, on shapes copied so that no two threads share one (ADR024,
settling the kernel's race, #3), with progress and Cancel in the status
bar; then it added `cut gems`, every seat cut in one step, prong heads,
gems in a row along a curve, halos and pavé, each made from its gems
when the command runs, with no link kept back to them (ADR025). A ring
can now be sized, shaped, cast in an alloy, set with stones in heads,
halos or pavé, seated and sent to a printer, all in one design, without
freezing the window.

M2's work came in nine pull requests: the scene kept per object,
selection, curves and curved solids, sweeps, booleans, fillets, STEP and
STL, object snaps with clicked points, and the gumball. The application
now models: curves drawn from typed or snapped points become solids by
sweeps, solids are combined by booleans and rounded by fillets, the
selection moves, turns and scales on a gumball, and a design leaves and
returns as STEP, with STL for printing. Four more pull requests, between
M2 and M3, then dressed M1's shell as a themed one: a dark theme with
icons of its own, every command on a ribbon and a Quick Commands dock,
view tabs, title menus, Properties and Recent docks, and a construction
grid with a status bar of modeling aids.

### Path history

- **2026-12-25** — Gave the interface its themes, its own window frame and
  its languages before the first release (M6), not after it, since they
  are what a newcomer meets first (ADR029, ADR030, ADR031).
- **2026-12-25** — Put a first release (M6) after the render studio and
  before the MCP server (M7) and pieces made from a description (M8), since
  an assistant would run the same commands a person does, and meet the same
  bugs.
- **2026-12-22** — Rendered with Blender 5.3 or newer, run as a separate
  program that the user installs, and not with LuxCoreRender linked in:
  Cycles keeps one wavelength along a whole path, which a gem's fire needs,
  and LuxCoreRender does not (ADR028, which amends ADR007).
- **2026-12-20** — Repaired an imported mesh with Manifold, serial and
  inside `geometry`, where repair means weld, check and unite and nothing
  more (no hole filling, no decimation), and built its solids directly
  instead of sewing them; sewing stays only for a mesh that does not close
  (ADR027, which amends ADR016).
- **2026-12-20** — Took openNURBS from an overlay vcpkg port of our own,
  since vcpkg has none: a pinned 8.x tag, static, included only in
  `geometry`, and every `.3dm` file read as untrusted input (ADR026).
- **2026-12-15** — Made a setting (a prong head, a halo's frame) a plain
  body made from its gem when the command runs, with no role or link back
  to it and no file format change: a moved gem leaves its setting where
  it was, and a different setting is made again rather than edited
  (ADR025). Pavé follows the rule with its beads raised in the metal
  itself.
- **2026-12-14** — Moved long geometry (booleans, cutters, settings, the
  print export) to one worker thread, one job at a time, on deep copies
  of its inputs, stoppable through the kernel's progress indicator, with
  the document busy meanwhile (ADR024).
- **2026-12-12** — Made a gem a B-rep solid that carries its gem as its
  role and is only ever made from it: placing it remakes the solid, and
  the operations that would reshape it refuse it rather than leave a
  stone whose solid no longer matches its gem (ADR022).
- **2026-12-10** — Gave designs a native file before the gem and ring
  tools, since STEP cannot keep a gem's or a metal's meaning: one binary
  `.lilivy` file, a JSON manifest read through SAX, shapes in
  OpenCASCADE's binary B-rep, no undo history, read as untrusted input
  (ADR021). STEP stays for interchange.
- **2026-12-08** — Built the themed shell — ribbon, Quick Commands, panels,
  view tabs, status-bar toggles — before M3, so the jewelry tools land in
  it: our own SVG icons through Qt Svg (ADR017), the theme from one table
  of colour tokens (ADR018), and every button a command run by name through
  the command line (ADR019).
- **2026-12-07** — Kept a design as STEP, with names, layers and colours,
  until a native format exists, and imported STL as a polyhedral B-rep
  rather than as display-only meshes (ADR016).
- **2026-12-06** — Chose direct modeling, without a feature history: shapes are
  edited rather than regenerated, and undo is the only history (ADR013).
- **2026-12-05** — Took OpenCASCADE, and next Qt and KDDockWidgets, from
  vcpkg rather than from Ubuntu's packages or from source builds in the
  tree (ADR011).
- **2026-12-05** — Chose C++ over a Rust core with C++ bindings (ADR008),
  and a ground-up application over a FreeCAD workbench (ADR007).
