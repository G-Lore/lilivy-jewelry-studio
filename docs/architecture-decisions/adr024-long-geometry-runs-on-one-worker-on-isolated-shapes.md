# ADR024: Long geometry runs on one worker, on isolated shapes

- Status: Accepted
- Date: 2026-12-14
- Issue: #3

## Context

Every geometry operation runs on the UI thread today. A union of a shank
and a head, a difference of a ring and its gems' cutters, and the overlap
check of an export for printing take seconds on a real jewel, and pavé
will multiply the solids in each. The window freezes for all of it, and
nothing can stop it once it has started.

Running that work on another thread meets #3. A `Shape` holds an
OpenCASCADE shape, and copies of a `Shape`, a moved placement of a solid
and the shapes an undo history keeps share faces, edges and vertices with
each other. Tessellating stores triangles on the faces and polygons on
the edges; a boolean reads every face, edge, surface and curve of its
inputs. If the UI thread meshes a document's shape while a worker reads
the same faces, the two race inside the kernel. A rule on one function
("two threads must not tessellate shapes that share faces") cannot be
kept by its callers: which shapes share faces is invisible from outside
`geometry`.

The work to move is the work that grows with the selection: `union`,
`difference`, `intersection`, `cutter`, `cut gems`, `head`, `gems along`,
`halo`, `pave` and File > Export for Printing. Primitives, curves,
sweeps, one gem placed per click, fillets and chamfers, transforms and
file open and save stay on the UI thread: they are short, or they read
and write the document as they go.

The options:

1. **An executor inside `geometry`**, which starts its threads and hands
   results back.
2. **`QThread` or `QtConcurrent` in `ui`**, with a lock or a convention
   around the shapes.
3. **OpenCASCADE's own parallel mode** (`SetRunParallel(true)`, over TBB).
4. **A lock per shape**, held by whoever meshes or builds on it.
5. **One worker thread in `ui`, on deep copies**, with a cancellation and
   progress token from `geometry`.

## Decision

We will run long geometry on one worker thread owned by `ui`, one job at
a time, on shapes no other thread can reach (option 5).

`geometry` stays free of threads and of Qt. It gives the worker what it
needs and starts nothing:

- **`Interrupt`** (`interrupt.hpp`), built from a `std::stop_token`. An
  operation polls `stopped()` between its steps and, through a progress
  indicator of the kernel's, from inside each `Build`; it reports its
  progress with `report`, and `stage` splits an operation of several
  kernel runs into stages, since each run counts from 0 again. Another
  thread reads `fraction()`. Both sides share only the token and atomics:
  no callback crosses threads.
- **`GeometryErrorKind::Cancelled`**, the error of an operation that saw
  a stop: the kernel's user-break alert, or a stop seen between steps.
  A cancelled operation leaves its inputs as they were.
- **`isolated(shape)`**, a deep copy (`BRepBuilderAPI_Copy` with its
  geometry copied and no triangulation) sharing no face, edge, vertex,
  surface or curve with its source.
- **`Interrupt` overloads** of the three booleans and of
  `export_print_stl`. The signatures without one call them with
  `Interrupt::never()`, which never stops and records nothing.

The isolation rule settles #3: **a shape handed to another thread is
`isolated` first, on the thread that owns it, and a thread touches only
shapes it owns** — the ones it was handed and the ones it made. No
kernel shape, surface or curve is then reachable from two threads,
whatever the UI thread does meanwhile.

`ui` builds the rest (B3 of the `m3b-settings` track): one runner, owned
by the document's controller, on a `std::jthread`. A job is given its
inputs isolated, and the display meshes they need copied, on the UI
thread; it returns a *landing*, a function the runner calls on the UI
thread once the job's thread is done with everything it made, which
pushes one undoable edit or shows an export's report. While a job runs
the document is *busy*: every command that would change it is refused
when it is given, not when its edit arrives; views, the camera, the
selection and Properties stay live. Esc cancels the job.

We rejected option 1 because `geometry` would start threads and would
still need Qt, or an equivalent, to bring a result back to the UI thread;
the layer's tests would need a running event loop.

We rejected `QThread` and `QtConcurrent` (option 2) because
`std::jthread` gives a `std::stop_token` for nothing and joins itself,
and keeps cancellation testable in `geometry` without Qt. The lock or
convention they would need is option 4's or option 5's anyway.

We rejected OpenCASCADE's parallel mode (option 3): its threads would
mesh and read the same shared faces among themselves, and it needs a TBB
build of the kernel on every runner, a cold rebuild of the dependency
cache. Every boolean keeps `SetRunParallel(false)`.

We rejected a lock per shape (option 4) because the faces a lock would
have to cover are shared across shapes the lock's owner cannot see: a
copy, a moved placement and an undo step's shape hold one face between
them, so a lock per `Shape` guards nothing, and a lock per face would
reach into every kernel call. We rejected keeping the rule as a
convention, as #3 found it, because nothing checks it.

## Consequences

- A job pays a deep copy of its inputs on the UI thread before it starts.
  It meshes its results for display itself, on the worker, where it owns
  them, so the edit it lands is ready to draw and the UI thread meshes
  nothing.
- No `TShape`, surface or curve is reachable from two threads. The
  isolation test checks the copy shares none of them with its source,
  down to the surfaces, the 3D curves and the curves on faces; a second
  test runs a difference on a thread while the test's own thread meshes,
  fillets and finds surface points on the sources, under ASan and
  Valgrind. Neither proves the kernel keeps no static state the two
  threads share: OpenCASCADE is uninstrumented, so ThreadSanitizer cannot
  check it, and the second test can only catch a race that crashes or
  reads freed memory.
- A stop reaches the kernel through its progress indicator, which
  OpenCASCADE 8.0.1's booleans poll as they go (a test sees the kernel's
  user-break alert): a stop is seen at the kernel's next check, not at
  once. Work between kernel runs, such as meshing a solid for printing,
  sees it only between steps.
- CODING_STANDARD.md §5.1 is amended: besides data that is immutable or
  guarded by a mutex, threads may share atomics holding a stop flag or a
  progress value, which is all an `Interrupt` shares; `Interrupt::never()`,
  a static, records nothing, so no thread writes it.
- One job at a time: while one runs, a second long command, like every
  command that changes the document, is refused ("Busy"), until the first
  lands or is cancelled.
- The worker and the busy document are `ui`'s, described in
  ARCHITECTURE.md once B3 lands; this record covers the whole design so
  that the two halves are reviewed against one rule.

## Amendment: File > Import is a job (2026-12-21)

*Amended 2026-12-21 (track `m4-interchange`, I4), for
[ADR026](adr026-opennurbs-through-an-overlay-port.md)'s "one thread at a
time":* File > Import of **every** format, STEP, STL and Rhino `.3dm`,
runs as a job, and leaves the list above of what stays on the UI thread.
New, Open and Save stay there.

- **Why every format, not `.3dm` alone.** openNURBS keeps statics of its
  own, and is called only inside a job so that they never see two
  threads; one job at a time is then the whole of that rule. The other
  formats are slow too: an STL file at its cap of 50,000 triangles takes
  about 18 s to import in a debug build (ADR016's amendment measured
  18.6 s for a sphere of 50,624, the cost linear in the count), and every
  face of every format is meshed for display
  besides. None of the three should freeze the window, and one path for
  the three is one path to test.
- **What the job is given.** No shape: an import reads none from the
  document. The layer table is copied on the UI thread, a value of
  `core` that shares nothing, so that the job can match the file's layers
  to the document's, refuse a locked one, and know the ids the layers it
  adds will get (`LayerTable::next_id`). The document is busy while the
  job runs, so the table it lands on is the one it was copied from.
- **What runs on the worker.** Reading the file, converting it, checking
  each shape, and meshing it for display (`Edit::add_object`): every
  shape there is one the job made, so it owns it, as the rule above
  asks. The landing pushes the one edit, and says what was left out.
- **Refused at once, on the UI thread:** a kind of file Import does not
  read, an STL file whose layer, the current one, is locked, and any
  import while another job runs. A file that cannot be read, or a STEP
  or Rhino file naming a locked layer, is refused when the job lands,
  in the status bar, as before. A cancel lands nothing.
- **Consequence.** The kernel's STEP reader takes no interrupt: a STEP
  import sees a cancel only before it reads and between the objects it
  meshes, so a cancel during the read waits for it to end. The landing is
  dropped all the same, so nothing is added. Export Selected and Export
  All stay on the UI thread, now refused while a job runs, as Import is:
  what they would write is the document without the edit about to land.
  `.3dm` export joins the job list when it is written (I5).

## Amendment: File > Open is a job, and a STEP import can be stopped (2026-12-31)

*Amended 2026-12-31, for #216 and #43:* File > Open, and the design named on
the command line, run as the job "Open". New and Save stay on the UI thread.

- **Why.** A design is read, checked and meshed for display whole, which for
  a large one is a wait the window did not answer in, and for a file made on
  purpose could be one without end.
- **What the job is given.** Nothing of the open document. It makes a
  `Document` of its own, whose every kernel object it made, and the landing
  hands that whole to `DocumentController::replace_document`. The open design
  stays until then: a refusal or a cancel leaves it as it was, its unsaved
  changes too.
- **What a cancel stops.** The reading, between two shapes; the meshing,
  inside a shape too, since the kernel polls the interrupt there.
- **The STEP reader, too,** takes the interrupt since then, through the
  kernel's progress: a cancel stops it while it makes the shapes, where the
  amendment above says it waits. Parsing the file is still one step.

## Amendment: `.3dm` export is a job (2026-12-21)

*Amended 2026-12-21 (track `m4-interchange`, I5), as the amendment above
said it would be:* Export Selected and Export All to a `.3dm` file run as
the job "Export", since openNURBS is called only inside a job. STEP and
STL export stay on the UI thread.

- **What the job is given.** Each object to write, its shape
  `geometry::isolated` on the UI thread, with its name, layer path and
  colour as values; nothing the job reads is reachable from the document.
  A command waiting for input is ended first.
- **Where it writes.** Into a folder of its own beside the file, which
  the landing moves into place, as Export for Printing does: a cancel,
  however late, or a refusal leaves the file that was there.
- **What it lands.** No edit: the landing only moves the file and says,
  in the status bar, that it was written or why it was not.
