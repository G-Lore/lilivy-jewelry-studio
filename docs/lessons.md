# Lessons

> Bug post-mortems and process lessons. Decisions live in
> [architecture-decisions/](architecture-decisions/README.md), point-in-time session records in
> [history/](history/README.md); this file is the "what bit us and what
> transfers" companion. One entry per incident: Symptom / Root cause / Fix /
> Lesson. Newest first.

## 2026-12-21 — A debug-only sanity check can destroy the data it guards

**Symptom.** The Rhino reader's pull request was green on Linux and
failed six tests on the `msvc` job alone. Every name came back as
openNURBS's default ("Layer 01", "InstanceDefinition 01") or as none.
Setting a name and adding the component to a model kept it; the bytes
openNURBS wrote held no name at all.

**Root cause.** In a Debug build on 64-bit Windows, `ON_wString::IsValid`
treats a string stored above 8 TiB as corrupt memory and empties it, and
the archive writer calls it on every string before writing it. That bound
dates from Windows' old 8 TiB user address space; since Windows 8.1 it is
128 TiB, and Windows 11 put our heap at about 18 TiB. The check emptied
every real string, then reported "crash prevented" through `ON_ERROR`,
which no test checks.

**Fix.** A third patch in the overlay port raises the bound to 128 TiB
(ADR026). The six tests pass on MSVC Debug again.

**Lesson.** A library's debug-only checks are compiled into fewer builds
than the rest of it, and can rest on assumptions about the platform that
have gone stale. When one platform's Debug build loses data that another
platform keeps, test the library's own write and read before suspecting
our conversion: write the bytes out and look for the value in them. Here
two probes found it, where reading our own code would have found nothing.

## 2026-12-20 — A narrowed read can succeed and read nothing

**Symptom.** The first run of the Rhino reader's tests (track
m4-interchange, I3) failed 18 of 23. Every fixture "holds no object that
can be imported", and bytes that are no `.3dm` file at all were not
refused. The openNURBS archive test written a milestone earlier passed,
on the same library and the same kind of file.

**Root cause.** The reader called `ONX_Model::Read` with a table filter,
to read only the settings, layer, block and object tables. In openNURBS
8.35 that function reads the object table only when the filter leaves
the object table *out*, an inverted test, and it carries on when the
first step fails, so garbage reads as an empty model. Both calls returned
success. The archive test had called `Read` with no filter, the one path
the library's own users take.

**Fix.** The reader runs the incremental steps itself and checks each
one's result (ADR026's amendment). Every reader test now imports objects,
and garbage is refused.

**Lesson.** A library's default call is the one its users have tested
for you. Its narrowing parameters (filters, options, modes) are not. When
code narrows a call, test the narrowed call on a fixture whose result is
known, and test from the start that the reader refuses garbage. A reader
that returns success and nothing looks the same as an empty file.

## 2026-12-07 — A file reader does more than read the file

**Symptom.** A security review of STEP and STL import (track
m2-modeling-core, M7), after two correctness reviews and a green gate
run, found two ways a file could hurt its user. A 4 KB STEP file made
the kernel open a second file it named, from any path: on Windows a
network share, which sends the user's credentials to its host. And 500
identical STL triangles held sewing for more than 15 minutes, on the UI
thread.

**Root cause.** Both were in the kernel, behind calls that did what
their names said. `STEPCAFControl_Reader::Transfer` always follows a
STEP file's external references, with no mode to turn it off; sewing
compares every free edge with every other within its tolerance. The
tests fed both well-formed files, which never reach either path.

**Fix.** A file that refers to another is refused before the transfer
(`STEPConstruct_ExternRefs`, which reads the references without opening
them). STL corners are snapped to a grid of the tolerance, a repeated
triangle is dropped and an edge of more than two triangles refuses the
file. Each with a test shown to fail without it. The STL fix stops
copies, not a crafted file of near-coincident triangles, which only
building the topology without sewing closes (#41).

**Lesson.** Before a kernel reads a file a user did not write, list what
the file can make it do besides return shapes: open other paths, recurse,
loop or allocate in proportion to something the file claims. Then probe
each with a hostile file, one that is small and well-formed and asks for
the worst. Correctness review does not ask these questions; give parsing
of untrusted input its own security pass.

## 2026-12-07 — A kernel API that passes its tests can still leak under memcheck

**Symptom.** The first gate run of STEP and STL interchange (track
m2-modeling-core, M7) was green on every unit test and failed memcheck with
eleven leaks, in both the geometry and the ui tests. Every stack ran
through OpenCASCADE code; ours appeared only as the caller.

**Root cause.** Four defects of OpenCASCADE 8.0.1, none in the calls'
documentation:
- `XCAFDoc_LayerTool` links a layer and its shapes through graph nodes that
  hold each other by handle. Closing or releasing the document leaves the
  cycle.
- The first `XCAFApp_Application::GetApplication()` builds a table of
  presentation drivers that is never freed.
- `RWStl` merges nodes through `Poly_MergeNodesTool`, whose map has no
  destructor to free its buckets. Every STL read leaked, about 8 MB for a
  12-triangle ASCII file.
- The STEP parser leaks a page of its error log on a file it cannot parse.

**Fix.** The XCAF document is made without the application, and every
attribute is forgotten before it is released, which unlinks the nodes. STL
is read by the project's own reader, since sewing merges the corners
anyway. A STEP file must start with `ISO-10303-21` before the parser sees
it, which keeps out a file that is not STEP at all; a damaged file that
starts as one still leaks (#40). No Valgrind suppression was added: each
leak also happens in the application, where a suppression hides nothing
from the user.

**Lesson.** Run a new kernel API under a leak checker on its own, one test
at a time, before building on it: the `asan` build's tests
(`build/asan/tests/... --gtest_filter=...`), whose LeakSanitizer reports
all four of these leaks when each fix is reverted. What only memcheck
sees is left to the local memcheck run, and reproduced one test at a time
when it reports (ADR023, CONTRIBUTING.md §Gates). A run of every test
mixes every test's leaks into one log. Before suppressing a third-party leak, ask whether the
application pays for it too. If it does, the fix is to avoid the leaking
path.
