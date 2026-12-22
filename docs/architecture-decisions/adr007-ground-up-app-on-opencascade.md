# ADR007: A ground-up application on OpenCASCADE, not a FreeCAD workbench

- Status: Accepted
- Date: 2026-12-05

## Context

The goal is a desktop CAD for jewelry: rings, halos, pavé, heads and prongs,
gems placed on curved surfaces, and photorealistic renders of metal and gems.
The target experience is a jewelry-focused, docked interface (gem picker,
dynamic commands, render studio beside four viewports), not a general
mechanical CAD.

Three routes were considered:

1. **A FreeCAD workbench.** FreeCAD already provides the OpenCASCADE kernel,
   a document model, undo, file I/O and a viewport, so a first prototype would
   take weeks. But a workbench lives inside FreeCAD's interface (its tree,
   property view and toolbars), its parametric recompute slows down with the
   hundreds of gems, cutters and prongs a pavé ring holds, its Coin3D viewport
   is dated, and rendering means exporting to another program.
2. **An application from scratch with its own geometry kernel** (for example
   one of the young pure-Rust kernels). Robust fillets, offsets and NURBS
   booleans are decades of work; no young kernel has them.
3. **An application from scratch on OpenCASCADE** — the same kernel FreeCAD
   uses, with our own UI, document model and renderer around it.

## Decision

We will build a standalone application on **OpenCASCADE (OCCT)** for B-rep
and NURBS modeling, with a **Qt 6 Widgets** interface and **KDDockWidgets**
for docking. Planned companions: **Manifold** for fast mesh booleans (pavé
cutters, STL output), **openNURBS** for Rhino `.3dm` interchange,
**OpenSubdiv** for subdivision surfaces, and **LuxCoreRender** for spectral,
dispersion-aware gem rendering.

We will not write a geometry kernel, and we will not build on FreeCAD.

All of these libraries are compatible with the project's licence,
**GPL-3.0-or-later**, which KDDockWidgets' GPL licence requires.

## Consequences

- The interface, the document model and the rendering are ours to shape around
  jewelry work.
- The work that a workbench would have given for free — viewport, selection,
  snaps, gumball, undo, layers, file I/O — is ours to build, and it comes
  before the jewelry tools. The roadmap orders it that way.
- *Amended 2026-12-22 by [ADR028](adr028-blender-as-a-separate-program.md):*
  rendering is not LuxCoreRender's but Blender's (Cycles), run as a separate
  program. LuxCoreRender's dispersion draws a new wavelength at every
  refraction over RGB weights, so it is not the spectral rendering this
  record took it for.
- OpenCASCADE throws exceptions and uses its own handle types; a `geometry`
  layer contains it, so the rest of the code follows the safe subset (ADR008).
- The licence is fixed at GPL-3.0-or-later while KDDockWidgets is a
  dependency.
