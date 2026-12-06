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

**2026-12-06** — M0 and M1 have landed. M1 came in five pull requests:
dependencies and the first geometry code, the Qt window, the viewports,
layers with undo, and the command line. The application now opens a window
with four viewports on a document of layered objects, edited through the
Layers panel and typed commands, all undoable. Next is M2, the modeling
core.

### Path history

- **2026-12-05** — Took OpenCASCADE, and next Qt and KDDockWidgets, from
  vcpkg rather than from Ubuntu's packages or from source builds in the
  tree (ADR011).
- **2026-12-05** — Chose C++ over a Rust core with C++ bindings (ADR008),
  and a ground-up application over a FreeCAD workbench (ADR007).
