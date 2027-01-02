# ADR027: An imported mesh is welded, checked and united with Manifold, and built without sewing

- Status: Accepted
- Date: 2026-12-20
- Issue: #41

## Context

An STL file became a B-rep by sewing (ADR016): one planar face per
triangle, each with its own edges, which `BRepBuilderAPI_Sewing` merged
within the modeling tolerance. That cost about linear in the triangle
count but large: 6.1 s for 5,008 triangles and 45 s for 33,506 in a debug
build, which is why STL import was capped at 50,000 triangles (#41).
Rhino `.3dm` files (ROADMAP rung M4) carry meshes too, and will go the
same way.

What was there to build on:

- **Building without sewing already existed.** `detail::polyhedron_solid`
  builds a gem's or a cutter's solid with one kernel vertex per position
  and one kernel edge per pair of positions faces share. `core::weld`
  joins positions within a distance, and `core::mesh_closure` counts the
  boundary and non-manifold edges of the result.
- **Manifold** (elalish/manifold, Apache-2.0) is at our vcpkg baseline,
  3.5.5, with Clipper2 (BSL-1.0). Its port builds it serially: it leaves
  `MANIFOLD_PAR` at `OFF`, so there is no TBB, and `MANIFOLD_DEBUG` at
  `OFF`. Its API, read in the 3.5.5 headers:
  - `Manifold(const MeshGL64&)` refuses, through `Status()`, a mesh that
    is not an oriented 2-manifold (`NotManifold`): every edge must be used
    by two triangles that run along it in opposite directions.
  - `BatchBoolean(…, OpType::Add)` unites, and `operator^` intersects.
  - A cancellation callback (`ExecutionContext`) is called from Manifold's
    side and observed only through `Status()` on deferred booleans.
  - There is no hole filling, and no decimation to a target count.
    `MeshGL::Merge()` says "There is no guarantee the result will be
    manifold."
- **What a mesh brings.** A scan or a printed part's STL often holds
  several closed shells, some of them overlapping (parts of one design
  exported together), and sometimes a shell wound inward: a cavity, as in
  a hollow casting. Some meshes do not close, and some close only within
  the tolerance across a T-junction that welding cannot join.

## Decision

We will import a mesh through one pipeline, `geometry::shape_from_mesh`,
which STL import uses now and the `.3dm` reader will use. Repair here
means three things, and only these:

1. **Weld.** Positions within `kModelingTolerance` are joined
   (`core::weld`). A triangle that then has no area, or that another
   before it has, in any corner order, is left out. An edge of more than
   two triangles refuses the mesh, as before.
2. **Check.** When every edge is then used by two triangles, the mesh
   closes. Each of its shells (triangles joined edge to edge) is handed to
   Manifold, and one that Manifold refuses refuses the mesh, naming it: a
   closed shell that does not wind one way is not a solid.
3. **Unite.** Bodies that overlap are united with Manifold's
   `BatchBoolean(Add)`, unless the caller asks to keep them apart
   (`MeshImportOptions::unite_overlaps`, on by default, owner's answer of
   2026-12-19). A body is an outer shell with its cavities, made one
   Manifold, so that no cavity is taken out of another body. Overlap is
   decided pair by pair: two bodies whose boxes meet overlap when the
   volume they share (Manifold's intersection) is more than a skin of the
   tolerance over the smaller one's outside. Bodies joined by overlaps
   form groups, and each group is united on its own; bodies that only
   touch stay apart, whatever other bodies of the mesh do, and a small
   overlap is not hidden by a large body elsewhere.

The topology is then built directly, as `polyhedron_solid` builds it:
each position one kernel vertex, each edge one kernel edge shared by its
two faces, and each edge's straight line on its face's plane stored
rather than projected again whenever a check asks. Each body is a solid.
Bodies come from how the shells nest: a shell is inside the smallest one
whose box holds its box and which winds around (by winding number) each
of up to eight points spread over it, since one point is not enough when
a body crosses another's wall. Each point is a triangle's centroid moved
the tolerance into the shell, off any surface the triangle rests on, such
as the floor of a cavity.
(Eight points, not the whole shell: a shell that only a small cap of
pokes through the wall of a body that is not convex can still be taken
for its cavity.) A shell facing inward just inside one facing outward is
a cavity of that one's body; any other shell is the outside of a body of
its own, and if it faces inward the part is taken as turned inside out
there: it and every shell within it are turned over, as sewing turned a
shell. So a file turned inside out whole, or one part of it turned so
and nested in another, comes out as if wound right. The result is checked once, by the kernel
(`BRepCheck`), as every imported shape is.

Only when edges remain that one triangle uses does the old sewing path
run, under its old cap of 50,000 triangles (`kStlSewCap`). Sewing still
closes what welding cannot: a T-junction, a gap within the tolerance.

Manifold lives in `geometry`, linked PRIVATE, and is included only
through `src/manifold_mesh.hpp`; no public header names its types, and
every call into it is made inside `detail::guarded`. It runs serially, on
the calling thread. Stops are polled through our `Interrupt` between the
pipeline's steps; no `ExecutionContext` callback is given, because
nothing here calls back across threads (ADR024).

Not provided, and rejected for now:

- **Hole filling.** Manifold has none, and guessing a surface over a hole
  changes the part. An open mesh stays an open shell.
- **Decimation.** Manifold cannot decimate to a count; `Simplify` merges
  only within a tolerance. A mesh over the cap stays refused.
- **Mesh-only objects, and mesh booleans in the document.** ADR016's
  reasons stand: every operation, the selection and the edit records
  would have to handle a second kind of object.
- **Manifold in `core`.** `core` links only the standard library
  (invariant 4).
- **Manifold's parallel backend.** It would bring TBB and threads into a
  layer that starts none (ADR024).

## Consequences

- **A closed mesh is built about three and a half times faster** than it
  was sewn: in a debug build (WSL2, 2026-12-20), a sphere of 3,480
  triangles took 1.2 s and one of 50,624 took 18.6 s, against 6.1 s for
  5,008 and 45 s for 33,506 sewn. Nine tenths of what remains is the
  kernel's check, which every imported shape passes; ADR016's amendment
  has the figures, and why the cap stays at 50,000.
- A mesh of overlapping closed shells becomes one solid per connected
  body, which the booleans, fillets and the print export take.
- A hollow mesh, a closed shell wound inward within another, becomes one
  solid with a cavity. Sewing made it two solids, one inside the other. A
  solid inside the cavity (a rattle) stays a solid of its own, and a
  hollow mesh with every triangle wound the other way is turned over
  whole.
- Deciding overlap costs one Manifold intersection per pair of bodies
  whose boxes meet, and nesting a winding number over the larger shell's
  triangles per sample, so a mesh of many small bodies within a large
  one's box (stones on a ring) pays about stones times the ring's
  triangles (#149; no longer, see the amendment of 2027-01-01).
- A closed shell that does not wind one way (a triangle turned over) is
  refused; sewing turned it (#146; turned since the same amendment).
- Two closed shells that share an edge are still refused, as before.
- Manifold and Clipper2 are new dependencies. On Linux they are static
  libraries; on Windows, Manifold is a DLL with Clipper2 linked into it.
- `polyhedron_solid` is unchanged for gems and cutters: their faces are
  made as before, and only a mesh's triangles store their edges' lines.

## Amendment, 2026-12-21: overlapping parts united for printing

Export for Printing refused solids that overlap, "union them, or leave
one out", since a slicer reads two overlapping shells as one part or as
none. Uniting them first is a boolean in the document, which changes the
design to make one file. The file is a mesh anyway, so the export can
unite on the mesh instead, with the library this record already brings.

**Decision.** `PrintOptions::unite_overlaps`, off by default (the owner's
answer of 2026-12-19, Q6). When it is set:

1. Overlap is found as before: a pair whose boxes meet, then its least
   distance, then its common volume by the kernel's boolean, past the
   cube of the modelling tolerance. One definition of "overlap" serves
   the refusal and the union, and solids that only touch stay apart.
2. Each solid is meshed, welded and checked closed, as before.
3. The solids joined by a chain of overlapping pairs form a group, and
   each group is united with `detail::unite` (Manifold's `BatchBoolean`,
   serial). The union must be closed and manifold (`core::mesh_closure`),
   and it takes the place of the group's first solid in the file.
4. `PrintReport::united` counts the solids that went into a union, and
   the triangle cap is checked again after it. `PrintReport::solids`
   counts a union's pieces that enclose a volume: two solids that overlap
   by less than the print deflection can mesh apart (two balls of 1 mm
   1.998 mm apart do), and stay two; a cavity is no solid.

The union is one more stage of the progress. `unite` polls the
`Interrupt` before each body and before the union. The export looks for
a stop at every one of its places, and a test can ask for one at any of
them through the internal `detail::export_print_stl` with a probe
(`print_checks.hpp`, #122).

Rejected:

- **On by default.** A union changes the part: overlapping solids are as
  often a mistake to fix as a join that was meant.
- **Unite every solid, overlapping or not.** One `BatchBoolean` of all
  shells would merge parts that only touch, which the export writes
  apart today, and pay for solids that need nothing.
- **Find overlap with Manifold (`shared_volumes`).** Faster on the mesh,
  but then the refusal and the union would disagree near the tolerance.

**Consequences.** A design whose parts overlap prints in one step,
without a boolean in the document. The union's volume is the meshed
solids' union: under the kernel's by what meshing at the print
deflection loses (0.4 % for a cylinder through a torus's tube of 1 mm,
at 5 µm). Where the surfaces cross, the union cuts new triangles, so a
file can hold more than its solids' meshes did.

## Amendment, 2027-01-01: turned triangles, edges along a line, many bodies

Three limits of the pipeline, each met by a file that could be written.

**A triangle wound against its shell is turned (#146).** Repair gains a
fourth thing, between the weld and the check, for a mesh that closes:
from one triangle of each shell, across the edges, every other is told to
run along their edge the other way, and the fewer of the two sides are
turned over to the way of the more. Which way most of a shell winds still
says whether it is an outside or a cavity. Nothing moves, so the surface
is the file's own. Manifold still refuses a shell no turning can help, a
closed surface with one side only. `MeshImportReport::turned` counts them,
and the user is told. A mesh that does not close is sewn, and the kernel
turns its triangles as it did before this record.

**A mesh with more than ten open edges along one line is not sewn
(#148, `kMostSewnAlongALine`).** `BRepBuilderAPI_Sewing` looks for the best
partner of an edge by asking the same of each candidate in turn, and so on
down, which grows with the orders they can be put in. Triangles slid along
one of their own sides, in a release build: ten took 0.05 s, fifteen up
to 3.2 s, twenty did not end in 20 s. It asks for no stop meanwhile. A
T-junction, which sewing is kept for, has two or three edges on a line.
Sewing is also given the import's `Interrupt`, which it polls between one
edge and the next.

**Many bodies in a large one's box cost little more than the large one
(#149).** The winding number takes triangles far from the point together,
as one small flat (a hierarchy of boxes; Barill and others, 2018), which
moves it by a few hundredths where the answer is 0 or 1. And a body's
overlaps are measured several at a time: those it meets whose boxes are
apart are intersected with it as one solid, and each piece of the result
is in the box of the one it came from. In a release build, a band of
50,000 triangles with 1,000 stones sunk in it imported in 14.0 s where it
took 18.3 s, and 5.4 s of it is the band alone; the rest is the union and
the kernel's check. The union can still cut a triangle thinner than the
tolerance, for which the mesh is refused (#234).

Rejected:

- **Welding that chains**, so that drifting copies become one. It moves a
  corner as far as the chain is long, and the slow case stays: copies ten
  tolerances apart were as slow.
- **Sewing with the kernel's non-manifold option**, which does not search
  so. It joins more than two faces along an edge, which is no solid.
- **A time limit.** The same file would import on one machine and not on
  another.
