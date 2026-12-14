# ADR015: UBSan's alignment check is suppressed in OpenCASCADE's headers

- Status: Accepted
- Date: 2026-12-06
- Issue: #25

## Context

Every test runs clean under ASan and UBSan, in the `asan` preset (Clang
19), with every check aborting at its first report: a gate (ADR008,
CONTRIBUTING.md §Gates).

OpenCASCADE 8.0.1's mesher breaks the alignment rule on every curved face.
`BRepMeshData_Model::AddFace` places each `BRepMeshData_Face` with an
`NCollection_IncAllocator`, whose `AllocateOptimal` advances its block by
the size asked for without rounding it up, though the class promises
aligned pointers. A face after an allocation of odd size lands on a 4-byte
boundary. A box happens not to trigger it; every cylinder, cone, sphere and
torus does. The behaviour is undefined, but harmless on x86-64, where a
misaligned 8-byte load is legal and costs nothing measurable.

OCCT comes from vcpkg uninstrumented (ADR011); what UBSan checks is OCCT's
header code compiled into our objects: handle and `TopoDS_Shape` copies,
`TopLoc_Location`, NCollection lists. One cylinder and one cone produce over
forty distinct reports, all with their innermost frame under the installed
`include/opencascade/` directory. The curve and primitive factories of
ROADMAP M2 cannot pass the gate until this is settled; the display tests of
a seam and a degenerated edge were taken out of #26 for the same reason.

UBSan's tools for this are limited:

- A suppressions file matches a report by its innermost frame only (its
  function, source file or module), never by a caller further up, so a
  report cannot be scoped to "inside `BRepMesh_IncrementalMesh`".
- UBSan reads the file only for a check built to recover. With
  `-fno-sanitize-recover=all`, a matching suppression still aborts.
- The module cannot narrow it: OCCT is linked statically, so its code and
  ours share one module.

Options considered:

1. A suppressions file for the alignment check, scoped to OCCT's headers,
   with alignment made recoverable and `halt_on_error=1` kept.
2. Leaving curved-face tests out of the `asan` run (a label or a filter),
   still running them under GCC and Valgrind.
3. Waiting for an upstream fix in vcpkg's OCCT; a local overlay port that
   patches `AllocateOptimal` is ruled out by the M2 plan, which adds no
   vcpkg port.
4. Suppressing the alignment check function by function: over thirty
   general-purpose OCCT functions (`handle<T>::BeginScope`,
   `TopoDS::Face`, …) that every OCCT call uses, as broad as option 1 in
   effect and longer to keep.

## Decision

We will take option 1. `tests/ubsan.supp` holds one line,
`alignment:*/include/opencascade/*`, and the `asan` test preset passes it in
`UBSAN_OPTIONS`. `cmake/Sanitizers.cmake` makes the alignment check, and no
other, recoverable (`-fsanitize-recover=alignment` after
`-fno-sanitize-recover=all`), so the file applies; `halt_on_error=1` stays,
so an alignment report the file does not match still ends the test.

The file follows the rules of `tests/valgrind.supp`: third-party code only,
never a file of ours, each line commented with what it hides and why.

Rejected: option 2 gives up the sanitizers on all curved meshing, which is
most of what the project will mesh; option 3 stops the milestone with no
date; option 4 is option 1 written out longer.

## Consequences

- Every check of ASan and UBSan still runs on our code: a misaligned access
  in `src/` or `tests/` halts the test. Checked when this was decided, with
  a deliberately misaligned call built with the same flags and the same
  suppressions file: it exits non-zero.
- A real alignment bug inside OCCT's headers would go unreported, on every
  path, not only the mesher's. That is the price of UBSan matching only the
  innermost frame; OCCT's own code was never checked anyway.
- Without the file the geometry tests fail the gate at the first curved
  face; that is how to see that it still matters after an OCCT upgrade.
- #25 stays open as the trigger: when vcpkg ships an OCCT whose
  `AllocateOptimal` rounds the size up, the line, the recover flag and this
  record's decision go, and this record becomes "Superseded".
- MSVC's ASan has no UBSan, so nothing changes on Windows.

## Amendment: `std::min<unsigned long>` (2026-12-14, #111)

Meshing a spline face reaches the same allocator defect through a frame
outside `include/opencascade/`. The mesher's `NCollection_CellFilter`
moves an `NCollection_LocalArray` into a list node that the allocator has
misaligned. The move reads the array's size through libstdc++'s
`std::min<unsigned long>`, so the innermost frame is
`bits/stl_algobase.h`, which the suppression above does not match. The
cutters of track m3a's A9 avoided spline faces for this reason. A tapered
ring shank (A10) cannot avoid them: it is a sweep whose profile changes
size as it goes round.

The owner chose, on 2026-12-14, a second line in `tests/ubsan.supp`:
`alignment:std::min<unsigned long>`. It matches by function, and only that
specialisation.

The options weighed:

1. This line.
2. A vcpkg overlay port that patches `AllocateOptimal`. It fixes #25 at
   the root, but it is a port of our own to keep, and CI would rebuild
   OCCT.
3. Not meshing spline faces under the sanitizers, as option 2 of the
   decision above. It was rejected for the same reason.

Consequences:

- A misaligned `unsigned long` that our own code passes to `std::min` is
  no longer reported. In the safe subset a misaligned reference comes only
  from a broken allocator, and ASan still checks every access, but the
  alignment check no longer covers that one function.
- Every other check still runs in `std::min`, and so does the alignment
  check in every other function of libstdc++.
- The line goes when the first one goes: when vcpkg ships an OCCT whose
  `AllocateOptimal` rounds the size up. #25, which the Consequences above
  name as the trigger, was closed when the first line landed, so the
  trigger for both lines is now #114.
