# Architecture

## The one-paragraph version

Lilivy Jewelry Studio is a desktop CAD application in three layers that depend
downward only: **`ui`** (Qt 6 Widgets with KDDockWidgets) drives
**`geometry`** (the only code that calls OpenCASCADE), which builds on
**`core`** (domain logic: units, ring sizes, gems, settings rules). The
structural decision that explains most of the rest is that **the geometry
kernel is quarantined**: OpenCASCADE throws exceptions, hands out its own
reference-counted handles, and is slow to start, so everything outside
`geometry` sees plain value types and `std::expected` results, and `core`
can be tested in milliseconds under Valgrind without a kernel or a display.

Only `core` exists today; the other layers are described so that the first
code written in them lands in the right place.

## Layers

### core

- **Holds:** domain values and rules that are true independent of any shape:
  strong unit types (`Millimetres`), ring-size scales, and — as they land —
  gem cuts and their proportions, metal alloys and densities, setting rules.
- **Depends on:** the C++ standard library only.
- **Must never know about:** Qt or OpenCASCADE, because its tests must run
  fast and memory-clean under Valgrind, and because these rules are the part
  most worth reusing (a command-line tool, a file converter) without dragging
  a kernel and a GUI along.
- **Enforced by:** `src/core/CMakeLists.txt` linking nothing else; convention
  beyond that.

### geometry (planned)

- **Holds:** every call into OpenCASCADE (and Manifold, openNURBS): shape
  construction, booleans, sweeps, fillets, tessellation, file import/export.
- **Depends on:** `core`, OpenCASCADE and the other geometry libraries.
- **Must never know about:** Qt, because a geometry operation must be
  runnable on a worker thread and in a test without a display.
- **Boundary rule:** no OpenCASCADE exception and no `Standard_Failure` ever
  crosses out of this layer — each public function catches and returns
  `std::expected` (ADR008).

### ui (planned)

- **Holds:** windows, docks, the command line, viewports, tool interactions.
- **Depends on:** `geometry`, `core`, Qt, KDDockWidgets.
- **Must never know about:** OpenCASCADE types — the viewport draws meshes
  the `geometry` layer tessellated, so the renderer can change without
  touching the kernel and the kernel can change without touching the UI.

## Components

| Component | Kind | Depends on | Purpose |
|---|---|---|---|
| `lilivy_core` | static library | standard library | Domain values and rules |
| `lilivy_core_tests` | test executable | `lilivy_core`, GoogleTest | Unit tests for `core` |

## Key data flow

The intended main path, for orientation: a **command** in `ui` → a
`geometry` operation returning `std::expected<Shape, GeometryError>` → the
document stores the shape → `geometry` tessellates it to a mesh → the `ui`
viewport draws the mesh. Rendering takes the document's meshes and materials
to LuxCoreRender.

## Why it is shaped this way

- **Valgrind is a gate** (ADR008). It slows a program twenty- to fiftyfold,
  so the code most worth checking for memory errors — the domain logic — must
  be testable without loading a kernel.
- **OpenCASCADE's error model is not ours.** Containing its exceptions and
  handles in one layer is what lets the rest of the code follow the safe
  subset.
- **Long operations leave the UI thread.** Booleans on a pavé ring take
  seconds; `geometry` not knowing Qt is what makes it safe to run on a worker.

## What this architecture refuses to do

- **Its own geometry kernel — never.** Robust NURBS booleans, offsets and
  fillets are decades of work (ADR007).
- **Plug-ins and scripting — not yet.** They would be a second API surface
  to keep stable and to keep safe; see [ROADMAP.md](ROADMAP.md).
