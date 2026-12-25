# ADR023: Valgrind memcheck runs in the local gate list, not in CI

- Status: Accepted
- Date: 2026-12-14
- Issue: #82

## Context

Since ADR020, Valgrind memcheck ran only in CI, as a step of the `gates`
job the `master` ruleset requires, and the local gate list left it out.
By master `8acf03a` it was most of that job again: 47 minutes of its 64 on
CI run 49346188977, bounded by one process, `lilivy_geometry_tests`, at
2,826 s, with `ui.main_window` at 1,480 s, `lilivy_core_tests` at 1,297 s
and `ui.command_panel` at 1,281 s. Every pull request waited on that run,
and the next track's eight pull requests would each have waited on it.

The GoogleTest executables are now sharded (six geometry and three core
CTest tests, `<executable>.<i>`, under GoogleTest's sharding protocol), so
`ctest -j` runs them side by side like the ui suites. On the 16-core WSL
machine the whole memcheck run then took 1,195 s at `-j 4`, every test
clean: about 4,500 s of work over four processes, so the total, not one
test, sets it. The longest test was Main Window, at 721 s; the shards
took 26 to 582 s.

The options:

1. **Keep memcheck in CI, inside `gates`** (ADR020), now sharded.
2. **Move it to a `memcheck` job of two matrix runners**, `memcheck (1)`
   and `memcheck (2)`, beside `gates`, each building the `debug` preset;
   the ruleset would require both checks.
3. **Run it only in the local gate list**, before every push, and not in
   CI.

## Decision

We will run Valgrind memcheck in the local gate list, the whole list at
`-j 4` before every push and again before the push of any commit that
answers review findings, and take it out of CI (option 3). The owner chose
this on #82's pull request, over option 2, which was the plan and was
built first. CI keeps every other line: the format check, the GCC build
and its tests, the ASan + UBSan build and its tests, lint, and the MSVC
job. The `workflow_dispatch` input that added `--track-origins=yes` to
CI's memcheck goes with the step; `VALGRIND_OPTS` adds it to a local run.

*Amended 2026-12-25 (#198):* the run is `scripts/memcheck.sh`, not a fixed
`-j 4`, which was the right number for one machine's 16 GB. The script runs
as many tests at a time as the memory available when it starts has room
for. When and where memcheck runs is unchanged.

We rejected option 1 on its cost: every pull request and every push to
`master` paid a memcheck run on four cores of a hosted runner, about as
long as its longest test plus everything that queued behind it.
ADR020 weighed the other side, a local run's cost against how often
memcheck alone finds something, at 401 s for a local run and about 15
minutes in CI. Both have grown since (1,195 s locally, 47 minutes in CI);
the owner weighs CI's wait on every pull request as the larger cost, and
takes the local run, and its reliance on being made, in exchange.

We rejected option 2 on what it adds for what it buys: two more runners
building the same tree on every run, two more required checks in the
ruleset, and a rule that renaming the job or its matrix values silently
un-requires memcheck. A sharded run is short enough locally (1,195 s)
to be paid before each push.

## Consequences

- Nothing on the forge checks memcheck. Invariant 2 holds by the local
  gate list alone; the pull request says the run was made, with its wall
  time, and the PR checklist asks for it. A leak or invalid access that
  only memcheck sees can land if a push skips it.
- LeakSanitizer, in CI's `asan` tests, still catches the kernel leaks
  memcheck found (ADR020 lists them). What memcheck alone sees,
  uninitialised reads and invalid accesses inside the uninstrumented
  libraries, has no CI backstop.
- A contributor needs Linux (WSL2 on Windows) for every push, not only to
  reproduce a CI failure: Valgrind does not run on Windows.
- The weekly CI run no longer runs memcheck, so a Valgrind regression from
  a new runner image or toolchain shows up in the next local run instead.
- CI's wall time is the `gates` job without memcheck; no required check
  changes, and the ruleset keeps `commits and hooks`, `gates` and `msvc`.
- ADR020 is superseded: its reasoning for leaving `--track-origins=yes`
  out of the gate's options still holds.
