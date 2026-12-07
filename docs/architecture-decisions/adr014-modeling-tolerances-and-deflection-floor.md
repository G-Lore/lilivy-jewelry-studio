# ADR014: Modeling tolerances and the display deflection floor

- Status: Accepted
- Date: 2026-12-06
- Issue: #5

## Context

Two numbers decide what the geometry layer accepts, and until the first
curved surfaces (ROADMAP M2, curves and primitives) neither was needed:

- **When two points are one.** A line between two points, a circle's
  radius, a cylinder's height: each factory must refuse an input too small
  to be a shape, before the kernel builds something degenerate from it.
  OpenCASCADE's own `Precision::Confusion()` is 1e-7 mm, a value for the
  kernel's arithmetic, not for what a user means.
- **How fine a display mesh may be.** `tessellate` and `display` took any
  positive, finite deflection (#5). A box meshes to two triangles a face
  whatever the deflection, but on a curved face the triangle count grows
  without bound as the deflection shrinks: `1e-12` mm asks for minutes of
  meshing or gigabytes, inside a `noexcept` call.

The scale of the work sets both. The finest detail a jewel carries (a
prong tip, a milgrain bead, a seat's bearing) is about 0.1 mm; lost-wax
casting and the printers that make its models resolve a few tens of
micrometres at best. A screen shows nothing finer than a pixel at the
closest zoom a jeweller uses.

Below the floor, a call can either be refused or clamped: given the floor
instead of what it asked for.

## Decision

We will keep three values in `geometry/tolerance.hpp`:

- `kModelingTolerance` = 1e-3 mm: two points closer than this are the same
  point, and a length below it is no length. A hundred times finer than the
  finest jewelry detail, and ten thousand times coarser than the kernel's
  confusion, so nothing the project accepts is a shape the kernel confuses
  with a point.
- `kDeflectionFloor` = 1e-3 mm: the smallest deflection `tessellate` and
  `display` take. A display mesh finer than a micrometre shows nothing a
  screen or a cast does.
- `kModelingExtent` = 1000 mm: the largest size a factory takes (a radius,
  a height, a side, an arc's circle), and the largest coordinate. It does
  not cap the distance between two points, which the coordinates bound. A curved face meshes to a number of triangles that
  grows with its size over the deflection, so the floor alone bounds
  nothing: a sphere of a kilometre's radius, meshed at 0.01 mm, would ask
  for hundreds of millions. The floor and the extent together bound it. A
  metre is ten times anything a jeweller models, a display stand included,
  and keeps every coordinate far inside the precision of a double at the
  micrometre.

A deflection below the floor is **rejected** as `InvalidArgument`, not
clamped. Every caller in the project passes a constant well above it, so a
value below it is a caller's bug, and a silent clamp would hide it: the
mesh would come back, slightly coarser than asked, and nothing would say
why. A rejection names the value and the floor.

Rejected:

- `Precision::Confusion()` as the modeling tolerance: it is the kernel's
  arithmetic tolerance, and a factory that accepts a 1e-6 mm cylinder
  hands the kernel a shape it will treat as degenerate in a later boolean.
- Different values for the tolerance and the floor: there is no detail the
  project models that a micrometre display mesh would miss, nor a modeling
  input a micrometre mesh could not show; one number is easier to reason
  about.
  They stay two constants because they answer different questions, and
  may part later (an export mesh for printing, say).

## Consequences

- Every factory validates its sizes, coordinates and point distances
  against `kModelingTolerance` and `kModelingExtent` before calling the
  kernel, and reports `InvalidArgument`.
- A shape that reaches the layer without a factory (an imported file, M7)
  is not checked against the extent; meshing it must bound its size
  another way.
- A test or a command that wants the finest mesh passes
  `kDeflectionFloor` itself; anything finer fails loudly.
- Changing any value is a change to this record: the plan's default
  (its Q5) for the first two, and the extent, added when the first curved
  primitives showed the floor alone did not bound meshing, are what the
  owner may still revise.
- The floor and the extent bound the work per face, not per shape: a
  shape with very many curved faces can still be slow to mesh. Meshing off
  the UI thread is the answer to that, not a higher floor.
