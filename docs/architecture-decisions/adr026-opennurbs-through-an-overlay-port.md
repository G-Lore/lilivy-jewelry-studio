# ADR026: openNURBS comes through an overlay vcpkg port, static, and stays in geometry

- Status: Accepted
- Date: 2026-12-20

## Context

ROADMAP rung M4 reads and writes Rhino `.3dm` files, the format most
jewelry designs reach us in. ADR007 planned openNURBS for it: McNeel's own
toolkit, and the only open reader of the format. This record covers how
the library reaches the build. The converters that use it come later in
the same rung.

What was found on 2026-12-19 and 2026-12-20:

- **vcpkg has no `opennurbs` port.** There is none at our baseline
  (`917aa25`), and none on microsoft/vcpkg's master of 2026-12-18
  (`27c5bb0`).
- **Upstream** is `mcneel/opennurbs`. It has no GitHub releases, only tags.
  - Its default branch is `9.x`. Its newest tags (`v9.1…`, `v9.2…`) define
    `VS_FF_PRERELEASE`: they are Rhino 9 WIP builds.
  - The newest 8.x tag is `v8.35.26251.13001`. The 8.x line reads files
    from Rhino 2 to Rhino 8.
- **Upstream's build** is CMake, C++17.
  - It builds a static `opennurbsStatic` and a shared `OpenNURBS` from the
    same sources.
  - It installs no CMake package.
  - Its header install list misses headers that `opennurbs.h` includes,
    `opennurbs_cpp_base.h` among them.
- **Upstream vendors three libraries:**
  - zlib, built with `Z_PREFIX` and `MY_ZCALLOC`. A branch named
    `jesterKing/fix_inflate_fast_crash_blender` points at a crash in its
    inflate.
  - On Linux, `android_uuid`, a copy of libuuid. It defines the same
    symbols (`uuid_generate`, …) as the vcpkg `libuuid` that fontconfig
    already brings into Qt's link, so in one static link they would collide.
  - On Linux, FreeType 2.6.3, which is built and linked but never used
    there: `OPENNURBS_FREETYPE_SUPPORT` is off outside Android.
    `opennurbs_system.h` says so.
- **Licence.** openNURBS's `LICENSE` file reads, in full apart from the
  zlib licence it appends:

  > Copyright (c) 1993-2018 Robert McNeel & Associates. All Rights Reserved.
  > Rhinoceros is a registered trademark of Robert McNeel & Associates.
  >
  > THIS SOFTWARE IS PROVIDED "AS IS" WITHOUT EXPRESS OR IMPLIED
  > WARRANTY.  ALL IMPLIED WARRANTIES OF FITNESS FOR ANY PARTICULAR
  > PURPOSE AND OF MERCHANTABILITY ARE HEREBY DISCLAIMED.

  The file states no grant, and GitHub reports `NOASSERTION`. McNeel's page
  "What is openNURBS?"
  (<https://developer.rhino3d.com/guides/opennurbs/what-is-opennurbs/>,
  read 2026-12-20) says, under "Unlike other open development initiatives,
  alliances, or consortia:":

  > Commercial use is encouraged.
  >
  > There are no restrictions. Neither copyright nor copyleft restrictions
  > apply.

The options considered:

- **A vcpkg baseline bump.** There is no upstream port to bump to. A bump
  would also cold-rebuild OCCT and Qt (an hour and a half on MSVC,
  ADR011), on top of #131.
- **FetchContent or another in-tree build.** ADR011 rules out in-tree
  source builds. `cmake/Sanitizers.cmake` would also build openNURBS under
  UBSan with no recovery, and every preset would rebuild it.
- **A vcpkg port upstreamed first.** Weeks of review before we could use
  it, then a baseline bump.
- **An overlay port**, in this repository, which vcpkg in manifest mode
  builds like any other: outside our tree, with vcpkg's flags rather than
  ours, and kept in the binary cache.

## Decision

**We will build openNURBS through an overlay port**, `ports/opennurbs/`,
found through `vcpkg-configuration.json` (`"overlay-ports": ["./ports"]`).
It is still vcpkg in manifest mode (ADR011).

- **Pin.** We use the newest stable 8.x tag, `v8.35.26251.13001`, by the
  tarball's SHA512. The 9.x line stays out while it is a WIP (owner, plan
  question 2).
- **Static only.** The port calls `vcpkg_check_linkage(ONLY_STATIC_LIBRARY)`,
  and a patch drops the shared library from upstream's build. Its target is
  `unofficial::opennurbs::opennurbs`, from an
  `unofficial-opennurbs-config.cmake` that the port writes by hand. The
  port installs every top-level `opennurbs*.h` under `include/opennurbs`.
  It is the first static vcpkg library in the Windows build, where the
  others are DLLs. MSVC refuses to link objects that disagree on the STL's
  ASan container annotations (LNK2038 `annotate_string`,
  `annotate_vector`), and our MSVC ASan build links this library too. So
  on Windows the port compiles it with `_ANNOTATE_STL`. The STL then puts
  the annotation code in, active only under an ASan runtime, and leaves
  the mismatch check out: its own answer for a static library linked into
  both kinds of binary.
- **vcpkg's libraries, not the vendored ones.** A second patch builds
  against vcpkg's `zlib`, unprefixed and with zlib's own allocator. It
  defines the three prefixed names openNURBS calls, and on Linux it uses
  vcpkg's `libuuid`. The vendored FreeType is no longer built. The port
  deletes the three vendored directories before configuring, so nothing
  can build against them. The two patches are 86 and 121 lines long, and
  change 34 and 43 lines; the rest is context.
- **Strings in a Debug build on Windows.** In a Debug build on 64-bit
  Windows, openNURBS's string check takes a string stored above 8 TiB for
  a corrupt one and empties it. The archive writer runs that check on
  every string it writes. Windows has given a process 128 TiB of address
  space since 8.1, and on Windows 11 our heap lies above 8 TiB, so every
  name was written empty: six reader tests failed on the `msvc` job alone.
  A third patch (44 lines, 4 changed) raises the bound to 128 TiB. The
  bound is compiled only where `_DEBUG` is defined, so a Release build
  never had it.
- **Containment.** openNURBS is linked PRIVATE to `lilivy_geometry` and its
  tests, and to nothing else.
  - Only `src/geometry/src/rhino_include.hpp` includes `<opennurbs.h>`. On
    Windows it defines `NOMINMAX` and `WIN32_LEAN_AND_MEAN` first, and it
    never defines `OPENNURBS_IMPORTS`.
  - No public header names an openNURBS type. The library joins neither
    `core` (invariant 4) nor a module of its own: converting a `.3dm`
    needs OCCT and openNURBS in one translation unit, and `geometry` owns
    the kernel's types.
- **One thread at a time.**
  - `detail::rhino_session()` calls `ON::Begin` once per process, through
    `std::call_once`. `ON::End` is never called: it does nothing, and a job
    could still be running at exit.
  - Every `.3dm` read and write will run as a job on the one worker
    (ADR024), so openNURBS's statics never see two threads. File > Import
    is that job for a read, for every format (ADR024's amendment of
    2026-12-21).
- **A `.3dm` file is untrusted input, as a `.lilivy` file is (ADR021).**
  The reader, still to be written in this rung, will check the file's
  size before opening it. It will read only the settings, layers, instance
  definitions and objects. It will expand block instances under an
  instance cap and a nesting cap, refusing cycles, and never follow a
  linked block's file. It will clean names, check every shape with
  `import_refusal`, and keep the native format's layer and object caps.
  - A libFuzzer target will run the reader on bytes. Its seed corpus will
    be written at test time by openNURBS from our own code, so no binary of
    unknown provenance is committed.
  - **Residual risk:** openNURBS's reader is not hardened against hostile
    input either. A fault inside it is not an exception, and ends the
    process. A `.3dm` file is safe to open only from a source one trusts,
    as a `.lilivy` or STEP file is.
- **Scope.** We will import and export, exporting archive version 7, which
  Rhino 7 and later open (owner, plan question 3). Gems cross as plain
  bodies in both directions: no plug-in's gem data is read, and no role is
  written.

**Retirement.** This record is reopened when either of two things happens.
One is an upstream vcpkg port: we drop the overlay and take the port at a
baseline bump. The other is a stable Rhino 9 release: we choose the line
again, since files saved by Rhino 9 may then be what users send.

## Consequences

- A new package joins the manifest without a baseline bump: zlib and
  libuuid are already in the tree through Qt, so only openNURBS builds.
  Its cold build, Debug and Release, took 33 s on the WSL2 machine (17
  jobs). On CI's runners, in PR #145's first run (2026-12-20, run
  50637207813), every other package came from the cache:

  | Job | Cold build of the port | Whole job |
  |---|---|---|
  | `gates` (Linux, `x64-linux`) | 1.2 min | 18 min 44 s |
  | `msvc` (Windows, `x64-windows`) | 1.2 min | 35 min 18 s |

- Both CI cache keys hash `ports/**`. An edited portfile changes neither
  manifest, so without the hash the key would still hit, the save step
  (which runs only on a miss) would never run, and every later run would
  rebuild the port.
- The patches are ours to carry. A new pin re-applies them, or fails to
  apply and says so, at the same tag bump that changes the SHA512.
- openNURBS's licence has no SPDX identifier, so the port declares
  `"license": null`, and the evidence is the two texts quoted above
  (owner, plan question 1). We read it as compatible with GPL-3.0-or-later:
  the file sets no terms to conflict with, and McNeel states no restriction.
- openNURBS's headers compile into our translation units under every gate:
  GCC `-Werror`, Clang with ASan and UBSan, Valgrind, lint, and MSVC
  `/W4 /WX /permissive-`. They come in as SYSTEM includes, as OCCT's do.
  `tests/geometry/rhino_archive_test.cpp` writes and reads an archive to
  prove it.

## Amendment, 2026-12-20: the reader as built

ROADMAP rung M4's reader, `import_3dm` (`rhino.hpp`), is built as the
Decision planned. It runs in `rhino_reader.cpp`. The B-rep converter
runs in three sources of its own: `rhino_nurbs.cpp` makes each face's
surface, its parameter curves and its vertices, `rhino_brep.cpp` builds
the face's edges and wires on them, and `rhino_sew.cpp` sews the faces.
clang's analyzer, inlining kernel code into its caller, reports a release
in `Standard_Transient` that never happens wherever a kernel handle is
dropped. It does not follow a call into another source, and no handle
crosses between these three.

**Reading.** The reader does not call `ONX_Model::Read`. In 8.35 that
function reads the object table only when the table filter leaves the
object table *out* (`if (0 == (object_table & table_filter))`). It also
goes on when `IncrementalReadBegin` fails, so bytes with no start section
read as an empty model. The reader calls the incremental steps itself,
with a filter of the settings, layer, block and object tables. It refuses
the file when any step fails, or when the archive counts a critical error
or a bad CRC.

**The caps.**

| What | Cap | Name |
|---|---|---|
| A `.3dm` file | 512 MiB, refused unread | `kRhinoFileCap` |
| A STEP file (#44) | 256 MiB, refused unread | `kStepFileCap` |
| Objects that block instances place, at every depth | 10,000 | `kRhinoInstanceCap` |
| Their geometry, as openNURBS holds it, once for every placement | 512 MiB | `kRhinoPlacedCap` |
| How deep blocks nest | 32 | `kRhinoNestingCap` |
| Objects and layers | as for a `.lilivy` file | `kNativeObjectCap`, `kNativeLayerCap` |
| The sewing tolerance | the file's absolute tolerance, at least `kModelingTolerance`, at most 0.1 mm | `kSewingCeiling` |
| A vertex's own tolerance | placed with the brep, at least the sewing tolerance, at most 0.1 mm | `kSewingCeiling` |

The instances are counted before anything is converted. Each block's
count (how many objects it places and how deep it goes) is found once and
kept, by a walk that keeps its own stack rather than recursing. A block of
two blocks of two..., however deep, so costs one visit per block, not one
per placement, and a count past the cap stops growing. A block met again
while it is being walked is a cycle, and the file is refused. An instance
of a linked block, or of a block the file does not hold, is left out and
named. A block linked and embedded is read from the copy the file keeps.

Ten thousand placements are few, but not when each is a large mesh: a
file of under a megabyte can place a 3,600-quad mesh 10,000 times. So the
objects instances place are also summed by their size in memory
(`ON_Object::SizeOf`), each once for every placement, and the file is
refused past 512 MiB, the most a file the reader takes could hold without
instances. An instance whose map, times those above it, is not an
invertible affine one (a coefficient not a number, a perspective, or a
volume ratio under 10^-12) is left out and named, since the converter
relies on an affine map for exactness and a solid for its volume. The
ratio is the instances' own: the file's unit is left out of it, or a file
in nanometres would lose every instance. A vertex keeps the tolerance
the file gives it, scaled as its instance scales it and held between the
sewing tolerance and 0.1 mm.

**The mapping.**

| In the file | Imported as |
|---|---|
| `ON_Brep` | its faces, sewn; solids, one per closed shell, where the brep is solid |
| `ON_Extrusion`, `ON_Surface`, `ON_SubD` | its `BrepForm()`, then as a brep |
| `ON_Mesh` | `shape_from_mesh` (ADR027), its quads split |
| `ON_Curve` | its NURBS form, a wire of one edge |
| `ON_InstanceRef` | what its block holds, placed, at every depth |
| anything else (points, annotations, hatches...) | left out, counted by kind |

A brep is built face by face, on each surface's NURBS form. The
placement (the instances' transforms, times the unit scale) is applied
to the control points, which is exact for any affine map. openNURBS
stores `order + count − 2` knots, and OpenCASCADE wants the first and
last added back. A plane stays a `Geom_Plane` when the placement keeps
angles. Each trim becomes the face's parameter curve for an edge of the
face's own. A seam's two trims become one edge with two parameter curves,
and a singular trim becomes a degenerated edge. A seam built as two edges
would still import, because sewing joins them. A test of the face alone,
before sewing, holds the seam to one edge. The edges' curves in space
are then built from the parameter curves (`BRepLib::BuildCurve3d`, every
edge but the degenerated ones, which it refuses). Sewing joins the faces,
and a mirror placement turns every face over (and a mesh's winding).

Where a face's NURBS form is parameterised otherwise than the face,
`GetNurbForm` returns 2: a surface of revolution, whose form does not
follow its angle. There a trim's own curve cannot be used. Instead, 32
points per span of it (at most 1,024) are mapped through
`GetNurbFormParameterFromSurfaceParameter`, and a C2 cubic is passed
through them at the trim's own parameters (`Geom2dAPI_Interpolate`). A
least-squares fit through the same points (`Geom2dAPI_PointsToBSpline`)
was tried first. On a cylinder's rim it diverged, to parameters near
10^14.

**Measured** (debug build, WSL2, 2026-12-20). Every fixture of
`tests/fuzz/rhino_fixtures.cpp` imports valid by `BRepCheck`, which
`import_refusal` requires. openNURBS writes each one at test time: a box,
a box in inches, a sphere, a capped cylinder, a plate with a hole, a
patch of a cylinder cut by a diagonal trim, a capped extrusion, a mesh, a
curve, nested and mirrored instances, a layer tree, a spoofed name, and
files to refuse or to import in part. On the sphere and the cylinder, the
farthest a converted edge's parameter curve strays from its curve in
space is 3.4 × 10^-6 mm, on the sphere's seam. The fuzz target runs the
24 files of the seed corpus once under ASan and UBSan in 1.1 s. The
whole suite under Valgrind took 38 minutes (2,264 s, four tests at a
time), with no error or leak.

## Amendment, 2026-12-21: the writer as built

ROADMAP rung M4's writer, `export_3dm` (`rhino.hpp`), is built as the
Decision planned. It runs in `rhino_writer.cpp`, which builds the model
and writes the file. The converter, which turns a shape into openNURBS
geometry, runs in three sources, for the reader's reason:
`rhino_out_nurbs.cpp` makes the kernel handles a face needs and copies
B-splines into openNURBS's, `rhino_out_face.cpp` makes a face and its
loops, and `rhino_out.cpp` the vertices, edges and curves. It writes an archive of version 70, which Rhino 7 and
later open, or of version 80 when asked (`RhinoExportOptions`); any other
version is refused. The model's unit is the millimetre and its absolute
tolerance `kModelingTolerance`.

**The mapping.**

| In the design | Written as |
|---|---|
| A shape with faces | one `ON_Brep`, from `BRepBuilderAPI_NurbsConvert` |
| A shape of edges only | one curve per wire: an `ON_NurbsCurve` for an edge, an `ON_PolyCurve` for several; then one per loose edge |
| A shape of faces and loose edges | refused: no one Rhino object holds both |
| The object's name | the object's name, cleaned (below); none if empty |
| Its layer path | one Rhino layer per level, each under the one above |
| Its colour | the layer's, where it is the layer's colour; its own otherwise |

A brep is built on the shape converted to NURBS. Each vertex and each
edge is added once, with the kernel's tolerance. An edge's curve is its
curve in space, made a non-periodic B-spline, placed, and moved at its
ends onto its vertices. Each face's surface is a non-periodic B-spline,
placed, with the face's orientation kept as `m_bRev`; the outer wire
comes first. Each edge of a wire becomes a trim on the edge's parameter
curve, turned as the edge runs in the wire, and a degenerated edge
becomes a singular trim, which must lie along a side of the surface. A
seam's two parameter curves become two trims of one edge.

*Amended 2027-01-01 (#161):* the kernel's conversion throws on the
boundary of a face that lies on a periodic spline surface and runs across
the end of its period. Such a face, and an edge on a spline curve likewise,
is first given a copy of its surface cut open where the face starts, with no
period and the same parameters. So is a face on an extrusion or a revolution
of such a curve. Where a face goes all the way round between two edges there,
its object's faces are sewn, since openNURBS asks for one edge, a seam,
where a surface closes.

openNURBS holds a loop to stricter terms than the kernel does. Its trims
must meet end to start within about 10^-10 in the surface's parameters,
while the kernel lets two parameter curves stop anywhere within their
vertex's tolerance. So the writer first checks that each trim ends at
the vertex the next one starts at, refusing the shape where it does not,
and then moves each pair of ends to their midpoint. This must happen
before the trims are made: `NewTrim` sets each trim's box from its curve
as it stands, and a curve moved afterwards leaves its start outside its
box, which `IsValid` refuses. A test of a plate whose first edge sits
10^-7 mm off its vertices, within their 10^-3 mm tolerance, keeps this.

*Amended 2027-01-01 (#162):* before it moves two ends, the writer measures
them. They, and the surface halfway between them, must be as near in space as the
tolerances of their edges and their vertex allow; else the shape is
refused. `IsValid` compares a
trim's ends with its edge's, and refuses one 0.025 mm off, but lets one
0.0015 mm off pass, which the kernel does not take for valid. No shape of
ours is known to be so: the kernel's conversion mends those tried, and the
test gives the writer one that is converted already.

Every brep is then checked with `ON_Brep::IsValid`. A shape openNURBS
refuses refuses the export: the object is named, with the first lines of
openNURBS's account, and no file is written. One such shape is a seam in
an inner loop, which the kernel takes and openNURBS allows only in an
outer one: a plate with a slit, an inner wire of one edge and its
reverse.

**Names.** openNURBS refuses a component name that starts with a bracket,
a space or a control character, and trims spaces. An object's name is
cleaned as for a `.lilivy` file, and it and each level of a layer path
are trimmed; one that starts with a bracket gains a `^`, the repair
openNURBS's own `ON_3dmObjectAttributes::SetName` makes. An empty level
is dropped, and a path with no level left is "Default". A layer is added
once per level, under its parent, with the colour of the first object
written on or below it. Rhino's layer names
ignore case among siblings, and `AddModelComponent` renames a sibling
that differs only in case: a layer "gold" beside "Gold" comes back as
"gold 02". `export_3dm` reports each such layer with both names, and the
status bar and the Command log say so (#163). Refusing the export would
stop the user for something Rhino can hold, and merging the two would lose
which object was on which.

**Writing.** The model is written to memory (`ON_Write3dmBufferArchive`),
then to a file beside the target, flushed to the disk and renamed over
it, as every writer of the geometry layer does (ADR021); a failure
on the way, a refusal or a cancel leaves the file that was there whole.
The cancel is polled between objects. The ui runs the export as a job on
isolated copies of the shapes (ADR024), into a staging folder beside the
target that the landing moves into place.

**Measured** (debug build, WSL2, 2026-12-21). Each of a box, a sphere, a
capped cylinder, a cube less a cylinder, a box filleted on all twelve
edges and a round brilliant of 6.5 mm is written, read back by
`import_3dm`, and found `IsValid` and solid. Its volume comes back within
2.2 × 10^-7 of the original, relatively, on the sphere, and within 4 ×
10^-16 on the planar ones; the tests allow 10^-6 and 10^-4. A line, a
circle and a closed polyline come back as wires of equal length.
