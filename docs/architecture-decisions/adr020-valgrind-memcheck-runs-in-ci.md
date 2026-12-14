# ADR020: Valgrind memcheck is a required CI gate, and leaves the local gate list

- Status: Superseded by [ADR023](adr023-valgrind-memcheck-runs-locally-only.md)
- Date: 2026-12-10
- Issue: #76

## Context

Every test runs clean under Valgrind memcheck and under ASan + UBSan
(ADR008), and CONTRIBUTING.md §Gates listed both for every local run
before a push, in the order CI runs them. The `gates` job runs the whole
list on every pull request and every push to `master`, and the `master`
ruleset requires that job, up to date, before a merge: nothing merges
without a clean memcheck run of its tip.

Memcheck was most of a gate run. On the three CI runs before the ui suites
ran in parallel, it took 44 to 60 minutes of a 64- to 83-minute `gates`
job: every ui suite ran in one process, on one core. Since PR #80 the one
ui test executable runs one suite per CTest test (`--suite`), which
`ctest -j 4` runs side by side. On its two CI runs so far memcheck took
19m49s and 19m46s, bounded by one test, `lilivy_ui_tests.command_panel`
(1185 s); locally, on a 16-core WSL machine, 897 to 939 s. It is still
the longest step of the CI job, where the ASan build and its tests take
under three minutes and lint under twelve (#78), and a branch runs the
local list at least once before its push and again after fixing review
findings.

Both memcheck runs also passed `--track-origins=yes`, which roughly
doubles them (2143 s against 1068 s for the ui suites on one binary,
#77). The option finds nothing more: memcheck reports the same
uninitialised-value errors without it, but not where each value was
created, which is what makes such a report quick to fix.

What memcheck finds that the local sanitizer gate does not:

- reads of uninitialised memory (MemorySanitizer would need every
  dependency rebuilt instrumented); in our own code, clang-tidy already
  refuses an uninitialised local or member;
- invalid accesses made inside OpenCASCADE, Qt and KDDockWidgets, which
  are built without instrumentation, so ASan checks only the accesses our
  code, GoogleTest and intercepted libc calls make;
- any memory error on the GCC build, the one memcheck runs on.

Leaks are not on that list. The four OpenCASCADE leaks found by memcheck
on 2026-12-07 (docs/lessons.md) were each brought back, by reverting its
fix, and the geometry tests run on the `asan` build: LeakSanitizer
reported every one and failed the run (the layer tool's handle cycle, 66
allocations; `RWStl`'s node map, 48.5 MB in 8; the XCAF application's
driver table, 17 allocations; a damaged STEP file's error page, 152 bytes
in 2, the same as memcheck), and passed it with the fixes in place.

Of the 21 pull requests merged so far, memcheck was the first gate to
report in five. Two were leaks: those four, and a viewport's OpenGL
function tables kept across contexts (PR #15), a leak of our own code that
was not tried under LeakSanitizer. Three were third-party reports that
became the three stanzas of `tests/valgrind.supp`. None was an
uninitialised read or invalid access in our own code. No failed CI run
has failed at the memcheck step.

The options:

1. **Keep memcheck in the local gate list.**
2. **Leave it to CI, where it stays required.** A memcheck-only finding
   shows up after the push rather than before it.
3. **Run it nightly, or weekly, instead of on every pull request.**
4. **Run it locally only on the tests a change reaches.**

## Decision

We will run Valgrind memcheck in CI, on every pull request and every push
to `master`, as part of the `gates` job the ruleset requires, and take it
out of the local gate list (option 2). Locally, the format check, the GCC
build and its tests, the ASan + UBSan build and its tests and the linters
remain.

Memcheck is still run locally in two cases, written in CONTRIBUTING.md
§Gates: to reproduce a memcheck failure from CI before fixing it, on the
one failing test and with origins tracked; and when the change is to the
memcheck run itself (its options, `tests/valgrind.supp`, or how CTest
starts a test), which no other gate exercises, the whole line.

We will leave `--track-origins=yes` out of the gate's options. It is added
back through `VALGRIND_OPTS`, which Valgrind reads on top of them: by hand
when reproducing a failure, or on a dispatched CI run
(`gh workflow run ci.yml -f track_origins=true`) for a failure that does
not reproduce locally. Without it, CI's memcheck step took 14m47s on this
decision's pull request (run 48528806467), bounded by `command_panel`'s
888 s, on a runner slower than the earlier ones (its GCC build took 134 s
against 85 s); a dispatched run of the same commit with origins took
20m28s (run 48528821929). A local run of every test, on the 16-core WSL
machine at `-j 4`, took 401 s of wall time, against 897 to 939 s with it;
the wall time is the longest test's, `command_panel`.

We rejected option 1 on the cost of a finding, at those figures without
origins. Kept local, memcheck costs about seven minutes of four cores on
every gate run, at least once per pull request, for every pull request.
Left to CI, a finding costs one red run, 18m36s from the job's start to
the end of the step on that run, unattended, followed by the targeted
local reproduction that is needed in either case. With LeakSanitizer
local, only what memcheck alone sees would go red in CI first; the record
above shows three such findings, all third-party, in 21 pull requests,
each of which ran the gate list at least once (four, if LeakSanitizer
would have missed PR #15's leak). Option 1 pays off only if a
memcheck-only finding came in about one of every three gate runs (401 s
against 1116 s). The other local gates are not held to the same sum
because none of them repeats a check another local gate already makes,
while memcheck's leak check is LeakSanitizer's.

We rejected a periodic run (option 3): invariant 2 needs every tip that
merges to be memcheck-clean, and a nightly run would let a leak land and
leave it to a bisect across pull requests. We rejected option 4: at
`-j 4` the step's wall time is its longest test, `command_panel`, and the
layers depend downward, so a change almost anywhere in `src/` reaches the
ui suites; leaving out the core or geometry tests saves nothing.

## Consequences

- A local gate run no longer waits for Valgrind: it is the build, the
  tests, the sanitizer build and lint.
- A memcheck failure costs a CI round trip: the branch is pushed, fails
  the `gates` job, and is fixed with a `fixup!` commit and a rebase before
  it can merge. Nothing merges that did not pass it.
- What makes memcheck a gate is now only the ruleset requiring the
  `gates` check. Renaming that job, or moving memcheck into a job of its
  own, un-requires it unless the ruleset names the new check; the
  memcheck step in `ci.yml` says so.
- A CI memcheck report of an uninitialised value no longer says where the
  value came from; the reproduction, or a dispatched run, adds it.
- A memcheck failure in CI that passes on a re-run with no change is a
  `bug` issue, and reopens this decision.
- Lint, not memcheck, is now the longest step of the `gates` job: 1355 s
  against 887 s on this decision's pull request (#78).
- Valgrind stays part of the WSL toolchain (CONTRIBUTING.md
  §Prerequisites), for the two local cases.
- ADR008's set of checks is unchanged; what changes is where one of them
  runs. The pull-request checklist no longer asks for a local memcheck.
