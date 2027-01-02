# ADR016: Interchange representation: STEP through XCAF, STL imported as a polyhedral B-rep

- Status: Accepted
- Date: 2026-12-07

## Context

The modeling core (ROADMAP M2) ends with STEP and STL import and export.
Three questions come with them:

- **What a STEP file keeps.** A jewel is several objects on named layers,
  drawn in their layers' colours. OpenCASCADE reads and writes STEP two
  ways: `STEPControl_Reader`/`Writer`, which carry shapes only, and
  `STEPCAFControl_Reader`/`Writer`, which carry names, layers and colours
  through an XCAF document. In OpenCASCADE 8 both live in the `TKDESTEP`
  toolkit, which links the XCAF toolkit (`TKXCAF`), and `TKXCAF` links the
  kernel's viewer toolkits (`TKV3d`, `TKService`, `TKVCAF`, and X11 on
  Linux), so the shapes-only reader would not keep them out of the link
  either.
- **What an STL file becomes.** STL is triangles and nothing else: no
  curved surface, no topology, no units (millimetres by convention). Every
  object of the document is a B-rep shape that the kernel's operations
  take. A mesh can enter as a B-rep (one planar face per triangle, sewn),
  as a second kind of object that holds only a mesh, or not at all until a
  mesh library arrives (Manifold, ROADMAP M4).
- **How a design is kept.** There is no native file format yet, and a
  user's work must survive closing the application.

## Decision

We will read and write STEP through XCAF (`STEPCAFControl_*`), AP214, in
millimetres, so that a file keeps each object's name, layer and colour. An
assembly is flattened on import: each part becomes an object, placed where
the assembly puts it. The import is refused, naming the part, if the
kernel finds a part invalid or one reaches further than ten times the
modeling extent (ADR014, `kImportReach`): a factory caps what it takes,
not how far what it makes reaches, and a design must survive its own
export; a file that reaches ten metres is in the wrong unit. A part that
large costs more to display: on a curved face the triangle count at a
given deflection grows with the face's size, so the bound ADR014's floor
gives at the extent grows about tenfold. An object's colour and
layer are those set on its part, else on one of the part's sub-shapes,
where some systems write them; the colour is the surface colour, else
the general colour, else the layer's, else grey; since an object is
drawn in its layer's colour, the colour only colours a layer the import
adds, and on export every object carries its layer's colour. A file
that keeps a part in another file is refused: the kernel's reader
opens such a file from whatever path the main one names, a network share
or a device included, before any check of ours; a design here is always
written as one file. The refusal takes any reference the kernel would
follow, so a file that only names a part's native file as its
associated document is refused too (#46).

We will import an STL file as a polyhedral B-rep: one planar face per
triangle, sewn within the modeling tolerance (ADR014), and made a solid
when the faces close, so that an STL object is a shape like any other.
Since every triangle is a face, which is sewn and checked one by one on
the UI thread, a file of more than 50,000 triangles is refused
(`kStlTriangleCap`). Measured on 2026-12-07 in a debug build (WSL2), a
sphere of 5,008 triangles took 6.1 s to import (2.8 s of it sewing, 1.6 s
checking the result) and one of 33,506 took 45 s: the cost is about linear
in the count. A binary file is refused from its header,
before its triangles are read, and an ASCII file too large to hold that
many triangles is refused unread. Sewing compares every free edge with
every other within the tolerance, so coincident triangles cost it far
more: 500 identical ones did not finish in 15 minutes. Corners are
snapped to a grid of the tolerance, a triangle met before is dropped,
and an edge of more than two triangles, which no manifold surface has,
refuses the file (so do two closed shells touching along an edge). That
stops copies of one triangle, not a file crafted with its corners
jittered across cell boundaries, which can still keep many coincident
triangles; building the topology without sewing (#41) closes it. STL
export writes the faces' display triangulation, binary by default. The
STL reader is the project's own, not OpenCASCADE's `RWStl`, whose node
merging (`Poly_MergeNodesTool`) never frees its map in OpenCASCADE
8.0.1, so that every read leaked, megabytes for an ASCII file; sewing
merges the corners anyway. A STEP file
must start with `ISO-10303-21` before the kernel's parser reads it, which
leaks a page of its error log on a file it cannot parse; a damaged file
that does start so still leaks it (#40).

*Amended 2026-12-20 by [ADR027](adr027-mesh-repair-with-manifold.md)
(#41):* an STL file is no longer sewn when it closes. Its triangles are
welded within the tolerance, a triangle with no area or met before is
left out, its closed shells are checked by Manifold and united where
they overlap, and the topology is built directly, each edge shared by
its two faces; only a mesh that does not close once welded is sewn, as
above, and only up to 50,000 triangles (`kStlSewCap`). Welding joins
corners by distance, not by a grid's cells, so the crafted file above,
its corners jittered across cell borders within the tolerance of the
first copy's, has its copies of a triangle met and dropped. Welding does
not chain, though: copies that drift, each within the tolerance of the
one before, keep some apart. Sewn, copies drifting along one of their own
sides did not end in 50 s from twenty on: their sides lie on one line, and
the kernel tries those it could join against each other in every order. It
is how many lie on one line that counts, not how near the copies are, so a
mesh with more than ten open edges along one line is now refused before
it is sewn (#148, [ADR027](adr027-mesh-repair-with-manifold.md)). The cap
on a file,
`kStlTriangleCap`, stays at 50,000
(owner's decision of 2026-12-20). The rule it was to be set by, the
largest of 50,000, 200,000 and 500,000 triangles a debug build imports
in 10 s or less, is met by none. Measured on 2026-12-20 in WSL2, a
closed sphere imported through the direct path, checked, took (the last
column: our code built for debug, against vcpkg's release builds of
OpenCASCADE and Manifold, building and checking the B-rep only):

| Triangles | Debug | Release OpenCASCADE |
|---|---|---|
| 50,624 | 18.6 s | 5.2 s |
| 199,808 | 74.5 s | 21.4 s |
| 499,848 | 188 s | 62.0 s |

About nine tenths of each is the kernel's check of the result
(`BRepCheck_Analyzer`), which every imported shape passes, and the cost
is linear in the count. Sewing, by the measurements above (45 s for
33,506), would take about 67 s at 50,000, extrapolated linearly.
Lowering the cap to the 10-second figure, about 30,000, would have
refused files that imported; raising it waits for a faster check, or
for import to leave the UI thread (ROADMAP rung M4, import as a job).

We will use STEP as the way to keep a design until a native format exists:
what it carries (shapes, names, layers, colours) is what a document holds
today.

Rejected:

- **`STEPControl_*`, names only.** It loses layers and colours, and keeps
  no viewer toolkit out of the link, since `TKDESTEP` depends on `TKXCAF`.
  It stays the fallback if the XCAF link ever breaks a gate.
- **Mesh-only objects.** A second kind of object would have to be handled
  by every operation, the selection, picking and the edit records; the
  kernel's booleans and fillets would refuse it anyway.
- **Deferring STL import to Manifold (ROADMAP M4).** It would leave the
  modeling core with no way to bring a scanned or printed part in.

## Consequences

- The geometry layer links `TKDESTEP`, `TKDESTL`, `TKXCAF`, `TKLCAF`,
  `TKXSBase` and `TKDE`, and through `TKXCAF` the kernel's viewer
  toolkits, although nothing draws with them (ADR012 stands); the
  top-level `find_package` names the `Visualization` component before
  `ApplicationFramework` and `DataExchange`, whose targets refer to it.
- An imported STL is heavy: each triangle is a face with its own edges, so
  fillets and booleans on it are slow, and the cap bounds the cost. A file
  over the cap needs a mesh library to decimate it first (ROADMAP M4).
- An STL object that does not close is an open shell; booleans and fillets
  refuse it, as they refuse every non-solid.
- *Amended 2026-12-20 by [ADR027](adr027-mesh-repair-with-manifold.md):*
  overlapping closed bodies of one STL file become one solid, and a
  shell facing inward just inside one facing outward a cavity of it; an STL object is no longer
  sewn when it closes, so its faces share their edges by construction.
- STEP as the save format keeps no undo history, no current layer and no
  layer visibility or lock; a native format will. *Amended 2026-12-10 by
  [ADR021](adr021-native-document-format.md):* the native `.lilivy` format
  now keeps a design, with its current layer, visibility and locks (still
  no undo history); STEP and STL stay interchange formats only.
- Object colours are not kept beyond their layer's, which a later object
  colour (a property of its own) would change.
