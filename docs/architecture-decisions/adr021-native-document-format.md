# ADR021: Native document format: one binary file, a JSON manifest read through SAX, shapes in OpenCASCADE's binary B-rep

- Status: Accepted
- Date: 2026-12-10
- Issue: #86

## Context

A design is kept today as STEP (ADR016), which carries shapes, names, layers
and colours, and loses the current layer, layer visibility and locks. The
jewelry tools of ROADMAP M3 add what STEP cannot carry at all: an object's
role (metal and alloy, a gem with its cut, size and frame). The application
needs a file of its own that keeps a document as the document holds it.

A design file is shared: sent to a collaborator, downloaded with a model.
Its reader is a parser of untrusted bytes, as the STEP and STL readers are
(#40–#46), and the reader of OpenCASCADE shapes it relies on was not
written for hostile input.

The options considered:

- **A ZIP container** (a manifest and one file per shape, as 3MF and
  FreeCAD's `.FCStd` do): a new vcpkg port, and archive paths to resolve
  safely (`..`, absolute names, duplicates), for no gain over a fixed
  layout written and read only here.
- **OpenCASCADE's OCAF document** (`.xbf`, with XCAF for names and
  colours): opaque to anything but OpenCASCADE, its version tied to the
  kernel's rather than ours, and the XCAF document leaks unless taken apart
  attribute by attribute (ADR016's reader does so).
- **STEP with a sidecar file** for what STEP cannot hold: two files that
  must travel together, and the STEP reader's cost and leaks on every open.
- **One file of our own layout**, holding a manifest and the shapes.

## Decision

We will keep a document in one `.lilivy` file of our own layout,
little-endian:

1. a header: the magic bytes `LILIVY\x1A\0`, the format version (`uint32`)
   and the manifest's length (`uint64`);
2. a manifest of UTF-8 JSON: `format` (`"lilivy"`), `app`, `units`
   (`"mm"`), the layers in display order (`name`, `colour` as three
   channels, `visible`, `locked`), `current_layer` and the objects in order
   (`name`, `layer`, `shape`), layers and shapes named by index;
3. a shape table: a count (`uint64`), then for each shape its length
   (`uint64`) and its B-rep in OpenCASCADE's binary form, written by
   `BinTools::Write(const TopoDS_Shape&, Standard_OStream&, bool
   theWithTriangles, bool theWithNormals, BinTools_FormatVersion, const
   Message_ProgressRange& = {})` **without triangulation or normals**, at
   format version 4 (OpenCASCADE 8.0.1's current), pinned so that a newer
   kernel's default does not change what a version 1 file holds.

There are no paths, no references to other files and no compression in
version 1. Ids, revisions and the undo history are not kept (the owner's
answer to the plan's first question): a document read back has ids of its
own, nothing to undo, and is marked clean.

**Versions.** The header's version is the format's. A file of a newer
version is refused by its number, never read in part. Every version has a
golden file, `tests/data/native/v<N>.lilivy`, written once by the version
that introduced it and read by a test in every later one. A key the reader
does not know is refused by name, so a writer that adds one must raise the
version; when enumerated values come (an alloy, a cut), an unknown value is
refused by name too.

Version 2 (track m3a, A3) adds one key to every object, `metal`: `null`
for a plain object, else its alloy's key exactly (`18k-yellow`, `core::kAlloys`),
an unknown one refused by name. A version 1 file is read with version 1's
keys, `metal` among the unknown ones, and its objects are plain; a
version 2 file must state `metal` for every object. Its golden file,
`v2.lilivy`, holds the version 1 design with its Shank in 18k rose gold.

Version 4 states nothing version 3 does not. It marks the files whose gems
have the facets that are made today: the fancy brilliants' were laid anew
for #104 and #105, so that what `core::facets` makes of a gem is no longer
the solid an older file holds of it. In a file older than version 4 a
gem's solid may therefore be of the earlier layout, as long, wide and high
as today's and of nearly its volume (`is_earlier_solid_of`), and is then
made again from the gem. `v3-cuts.lilivy` holds three such gems as the
version 3 writer saved them, and `v4-cuts.lilivy` the five cuts as version
4 lays them: a test that fails to open it says that a cut's facets have
changed again, which needs another version.

**Reading.** `load_document` returns the document only when all of the file
has been read. It builds the document by pushing edits, in an order a locked
layer cannot refuse: layer 0 renamed and recoloured, the other layers added,
the objects added (each meshed for display), then visibility, locks and the
current layer; the history is then cleared and marked clean. The layer table
and the edit records check a file's layers and objects as they check an edit
in the editor, so a document read from a file is valid by construction.
`save_document` writes a file of a random name beside the path
(`.lilivy-<16 hex digits>.tmp`, made only if no file has the name), flushes it
to the disk, renames it over the path and, but on Windows, flushes the folder
(`detail::replace_file`, which every writer of the geometry layer shares; an
export that runs as a job writes in a folder of its own, and `move_over` puts
that file in place by the same rules). So
an error leaves the old file whole, and after a crash or a loss of power the
path holds the old file or the new one, never part of one. Where the path is a
symbolic link, the file it leads to is replaced and the link stays. It refuses,
with nothing written, a document holding what the reader would refuse, its byte
caps included. A name is never why: the layer table and the edits that add an
object refuse one the reader would (`core::name_refusal`), so no document
holds it.

**Security posture.** The file is untrusted:

- a file larger than 512 MiB (`kNativeFileCap`) is refused before it is
  opened, and every length it states is checked against the bytes left
  before anything that long is allocated: the manifest's (also capped at
  4 MiB) and each shape's;
- the manifest is read with nlohmann-json's SAX interface into our own
  handler: no DOM is built, every value is checked as it comes, and
  anything outside the manifest's fixed shape stops the parse at once, so
  the depth reached is bounded (four) whatever the file nests. The library
  is never built with `JSON_NOEXCEPTION`, which aborts; anything thrown is
  caught at the geometry layer's boundary (`guarded`);
- at most 1,000 layers and 100,000 objects; names are valid UTF-8 (the
  JSON reader refuses invalid sequences, and so does a decoder of ours), at most 1,024 bytes, with no control character: C0,
  DEL, C1, or a bidirectional embedding, override or isolate, which can
  make a name in a list read as another (#44);
- a key missing, repeated or unknown, a value of the wrong kind or an index
  out of range refuses the file; so does an object whose shape is not its
  own (one shape per object, in order, as the writer puts them: an object
  naming another's shape would have it meshed again, so a small file could
  ask for a hundred thousand meshes of one detailed shape), and bytes left
  after a shape inside its blob or after the last shape;
- every shape is read inside `guarded`, then checked as a STEP part is
  (`import_refusal`): at most 64 levels deep, and of at most twenty million
  corners, or as many as it takes bytes, each part counted as often as it is
  named; valid for the kernel; and within `kImportReach`. Its mesh has at
  most twenty million triangles. Both limits are each shape's: nothing limits
  what a design may hold in all, so a limit on the file would refuse one that
  was saved. A file made of many such shapes can still ask for more memory
  than there is; opening it can be cancelled.

A libFuzzer target runs the reader (`tests/fuzz/native_reader_fuzz.cpp`,
built with the asan preset only, not MSVC). CTest runs it on its seed corpus,
`tests/data/native/`, each file once with no mutation; fuzzing proper is run
by hand, and what it finds is filed.

**Residual risk.** OpenCASCADE's binary B-rep reader trusts the blob: the
counts it declares become allocations, and its parsing is not hardened
against hostile input. Fuzzing it on 2026-12-10, for minutes, found inputs
that exhaust memory, and inputs that fault inside the kernel, which
`guarded` cannot catch (a fault is not an exception) and which end the
process. Its text form (`BRepTools`) reads the same way, so writing shapes as
text instead would not remove the risk. Until it is closed (#86), a
`.lilivy` file is safe to open only from a source one trusts, as the owner
expects of these files: one's own, or a trusted collaborator's. The same holds
for STEP (#43). The details are reported to OpenCASCADE's maintainers
privately first.

Rejected: ZIP, OCAF/XBF and STEP with a sidecar, for the reasons above;
the undo history in the file (owner, plan question 1); a DOM read of the
manifest (`nlohmann::json::parse`), which builds the whole tree of an
untrusted file before any check and throws from `get<>` on a wrong type.

## Consequences

- The geometry layer links nlohmann-json, privately; it is in `vcpkg.json`
  by name, though KDDockWidgets already brought it in.
- STEP is no longer the way a design is kept: ADR016's last consequence is
  amended. A design saves as `.lilivy`; STEP and STL stay interchange.
- A new field in the document (an object's role, A3) is a new format
  version, a new golden file and a reader that still reads the old ones.
- Reading a file meshes every object for display on the calling thread, as
  an import does; a file at the object cap is slow to open.
- Opening an untrusted `.lilivy` file can crash the application or exhaust
  its memory inside OpenCASCADE until #86 is closed.
