# Roadmap

## The strategy in one paragraph

A jewelry CAD for its owner's own design work, free and open source, built
on OpenCASCADE with a Qt interface (ADR007). The bet that orders everything
below: **the generic CAD plumbing comes before the jewelry tools** — a
viewport, selection, snaps, a gumball, undo and file I/O are what every
jewelry tool stands on, and building a halo generator before them would
mean building it twice. Rendering comes last, because a design that cannot
yet be modeled has nothing to render.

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
- **M5 — Render studio.** Metal and gem materials, LuxCoreRender with
  dispersion, batch renders. Depends on M3.

## Current position

**2026-12-10** — M0, M1 and M2 have landed. M2's work came in nine pull
requests: the scene kept per object, selection, curves and curved solids,
sweeps, booleans, fillets, STEP and STL, object snaps with clicked points,
and the gumball. The application now models: curves drawn from typed or
snapped points become solids by sweeps, solids are combined by booleans
and rounded by fillets, the selection moves, turns and scales on a
gumball, and a design leaves and returns as STEP, with STL for printing.
Four more pull requests, between M2 and M3, then dressed M1's shell as a
themed one: a dark theme with icons of its own, every command on a ribbon
and a Quick Commands dock, view tabs, title menus, Properties and Recent
docks, and a construction grid with a status bar of modeling aids.
Next is M3, the jewelry tools.

### Path history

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
